/* ============================================================
   SandeshAI — Arduino Uno firmware (I2C LCD edition)
   ------------------------------------------------------------
   Receives notices over Bluetooth (HC-05 / HC-06 on
   SoftwareSerial) and scrolls them on a 16x2 LCD driven
   through an I2C backpack (PCF8574).

   Wiring (4 wires total for the display):
     LCD backpack VCC -> Arduino 5V
     LCD backpack GND -> Arduino GND
     LCD backpack SDA -> Arduino A4
     LCD backpack SCL -> Arduino A5
   The backpack has a small contrast potentiometer on board —
   turn it gently until the characters are crisp.

   Serial protocol (plain text lines ending in "\n", 9600 baud):
     NOTICE|<priority 0-2>|<CATEGORY>|<text up to 100 chars>
     SPEED|<ms per scroll step, 150-800>
     TIME|<HH:MM>
     CLEAR
     PING
   The board answers one line: OK, ERR|<reason>, or PONG.

   Design notes:
   - The main loop never uses delay(): everything is driven by
     millis(), so Bluetooth messages keep arriving while the
     display scrolls.
   - The I2C address is auto-detected at startup: 0x27 first
     (most common), then 0x3F. The detected address is printed
     on the self-test screen, so a wiring problem is obvious.
   - The queue (5 notices x 100 chars) is mirrored into EEPROM
     after every change, so notices survive a power cycle.
   - Fixed strings use the F() macro to keep RAM usage safe on
     the Uno's 2 KB of RAM.
   ============================================================ */

#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <SoftwareSerial.h>
#include <EEPROM.h>

/* Arduino IDE: install "LiquidCrystal I2C" by Frank de Brabander
   (Library Manager: search for "LiquidCrystal I2C").
   If you use a different I2C LCD library, only the four display
   calls in this file change (init / backlight / clear / print). */

/* ---------- Pins and display ---------- */
SoftwareSerial bt(8, 9);                // RX = D8 (to HC-05 TXD), TX = D9 (to HC-05 RXD via divider)

const uint8_t BUZZER_PIN = 6;           // active buzzer +
const uint8_t LED_PIN    = 7;           // urgent-indicator LED (via 220 ohm)

/* I2C LCD: created after address detection in setup(). */
LiquidCrystal_I2C* lcd = 0;
uint8_t lcdAddr = 0x27;

/* ---------- Queue configuration ---------- */
const uint8_t MAX_NOTICES = 5;
const uint8_t MAX_TEXT    = 100;

struct Notice {
  uint8_t priority;                     // 0 normal, 1 important, 2 urgent
  char    category[8];                  // up to 7 chars + NUL
  char    text[MAX_TEXT + 1];
};

Notice queue[MAX_NOTICES];              // 5 x 110 = 550 bytes of RAM
uint8_t queueCount = 0;
uint8_t curIdx = 0;

char    timeStr[6] = "00:00";
bool    timeSet = false;

/* ---------- Display timing ---------- */
unsigned int  scrollInterval = 300;     // ms per scroll step (150-800)
const unsigned long START_PAUSE_MS       = 1000;  // 1 s pause at the start of each loop
const unsigned long URGENT_LED_TOGGLE_MS = 250;
const unsigned long BUZZER_ON_MS         = 150;
const unsigned long BUZZER_OFF_MS        = 150;
const uint8_t BUZZER_BEEPS               = 3;

/* ---------- EEPROM layout (1 KB total on the Uno) ---------- */
const int  EE_MAGIC_ADDR = 0;
const int  EE_COUNT_ADDR = 1;
const int  EE_SPEED_LO   = 2;
const int  EE_SPEED_HI   = 3;
const int  EE_DATA_ADDR  = 8;           // 8 + 5*110 = 558 bytes used, fits in 1 KB
const byte EE_MAGIC      = 0xA5;

/* ---------- Display state machine ---------- */
enum DispState { ST_IDLE, ST_PAUSE, ST_SCROLL };
DispState dispState = ST_IDLE;
unsigned long stateStart = 0;
unsigned long lastStepAt = 0;
uint8_t scrollPos = 0;
unsigned long lastLedToggle = 0;
bool ledState = false;

/* ---------- Buzzer pattern (non-blocking) ---------- */
uint8_t beepCount = 0;
bool    buzzOn = false;
unsigned long buzzTimer = 0;

/* ---------- Bluetooth receive buffer ---------- */
char   rxBuf[132];                      // longest command: NOTICE|2|URGENT|100 chars ~= 120
uint8_t rxLen = 0;
bool   rxOverflow = false;

/* ============================================================
   SETUP
   ============================================================ */
void setup() {
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);
  digitalWrite(LED_PIN, LOW);

  bt.begin(9600);                       // HC-05 / HC-06 default baud rate

  /* Detect the I2C LCD address, then initialise the display. */
  Wire.begin();
  if (i2cDevicePresent(0x27)) {
    lcdAddr = 0x27;
  } else if (i2cDevicePresent(0x3F)) {
    lcdAddr = 0x3F;
  } else {
    lcdAddr = 0;                        // nothing found on the bus
  }

  if (lcdAddr != 0) {
    lcd = new LiquidCrystal_I2C(lcdAddr, 16, 2);
    lcd->init();
    lcd->backlight();
    lcd->clear();
  }

  /* Startup self-test message. The detected I2C address is shown
     so that a wrong wire is immediately visible. */
  if (lcdAddr != 0) {
    lcd->setCursor(0, 0);
    lcd->print(F("SandeshAI"));
    lcd->setCursor(0, 1);
    lcd->print(F("LCD I2C 0x"));
    if (lcdAddr < 0x10) lcd->print('0');
    lcd->print(lcdAddr, HEX);
    lcd->print(F(" testing"));
  }
  delay(800);                           // the ONLY delay in the whole sketch (setup only)

  loadFromEEPROM();

  if (lcdAddr != 0) {
    lcd->clear();
    lcd->setCursor(0, 0);
    lcd->print(F("SandeshAI Ready"));
    lcd->setCursor(0, 1);
    lcd->print(queueCount > 0 ? F("Notices loaded") : F("Waiting for msg"));
  }
  delay(1200);

  dispState = ST_IDLE;
  stateStart = millis();
  renderIdle();
}

/* Probe one I2C address: returns true when a device answers. */
bool i2cDevicePresent(uint8_t addr) {
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}

/* ============================================================
   MAIN LOOP — fully non-blocking
   ============================================================ */
void loop() {
  readBluetooth();
  runBuzzer();
  runDisplay();
}

/* ============================================================
   BLUETOOTH RECEPTION
   ============================================================ */
void readBluetooth() {
  while (bt.available() > 0) {
    char c = (char)bt.read();
    if (c == '\n') {
      rxBuf[rxLen] = '\0';
      if (rxOverflow) {
        bt.println(F("ERR|LINE TOO LONG"));
      } else if (rxLen > 0) {
        handleLine(rxBuf);
      }
      rxLen = 0;
      rxOverflow = false;
    } else if (c == '\r') {
      /* ignore carriage returns */
    } else if (rxLen < sizeof(rxBuf) - 1) {
      rxBuf[rxLen++] = c;
    } else {
      rxOverflow = true;                // keep reading until newline, then reject
    }
  }
}

/* Dispatch one received command line. */
void handleLine(char *line) {
  if (strcmp(line, "PING") == 0) {
    bt.println(F("PONG"));
    return;
  }
  if (strcmp(line, "CLEAR") == 0) {
    queueCount = 0;
    saveToEEPROM();
    dispState = ST_IDLE;
    stateStart = millis();
    renderIdle();
    bt.println(F("OK"));
    return;
  }
  if (strncmp(line, "TIME|", 5) == 0) {
    handleTime(line + 5);
    return;
  }
  if (strncmp(line, "SPEED|", 6) == 0) {
    long v = atol(line + 6);
    if (v < 150 || v > 800) {
      bt.println(F("ERR|SPEED 150-800"));
      return;
    }
    scrollInterval = (unsigned int)v;
    saveToEEPROM();
    bt.println(F("OK"));
    return;
  }
  if (strncmp(line, "NOTICE|", 7) == 0) {
    handleNotice(line + 7);
    return;
  }
  bt.println(F("ERR|UNKNOWN COMMAND"));
}

/* TIME|HH:MM — validate digits and colon, then store. */
void handleTime(char *t) {
  if (strlen(t) != 5 || t[2] != ':') {
    bt.println(F("ERR|BAD TIME"));
    return;
  }
  for (uint8_t i = 0; i < 5; i++) {
    if (i == 2) continue;
    if (t[i] < '0' || t[i] > '9') {
      bt.println(F("ERR|BAD TIME"));
      return;
    }
  }
  if ((t[0] - '0') > 2 || (t[0] == '2' && (t[1] - '0') > 3) || (t[3] - '0') > 5) {
    bt.println(F("ERR|BAD TIME"));
    return;
  }
  strcpy(timeStr, t);
  timeSet = true;
  if (dispState == ST_IDLE) renderIdle();
  bt.println(F("OK"));
}

/* NOTICE|<priority>|<CATEGORY>|<text> — payload has the prefix cut off. */
void handleNotice(char *payload) {
  char *p1 = strchr(payload, '|');
  if (!p1) { bt.println(F("ERR|MALFORMED")); return; }
  *p1 = '\0';
  char *cat = p1 + 1;

  char *p2 = strchr(cat, '|');
  if (!p2) { bt.println(F("ERR|MALFORMED")); return; }
  *p2 = '\0';
  char *text = p2 + 1;

  int pri = atoi(payload);
  if (pri < 0 || pri > 2) { bt.println(F("ERR|PRIORITY 0-2")); return; }
  if (strlen(cat) == 0 || strlen(cat) > 7) { bt.println(F("ERR|CATEGORY TOO LONG")); return; }
  if (strlen(text) == 0) { bt.println(F("ERR|EMPTY TEXT")); return; }
  if (strlen(text) > MAX_TEXT) text[MAX_TEXT] = '\0';   // truncate to 100 chars

  /* The website strips pipes already; enforce it here too for safety. */
  for (char *q = text; *q; q++) {
    if (*q == '|') *q = ' ';
  }

  if (queueCount >= MAX_NOTICES) {
    if (pri != 2) { bt.println(F("ERR|QUEUE FULL")); return; }
    /* Urgent notices always get through: drop the oldest one. */
    removeNotice(0);
  }

  Notice *n = &queue[queueCount++];
  n->priority = (uint8_t)pri;
  strncpy(n->category, cat, 7);
  n->category[7] = '\0';
  /* Uppercase the category for a clean header line. */
  for (char *q = n->category; *q; q++) {
    if (*q >= 'a' && *q <= 'z') *q = *q - 32;
  }
  strncpy(n->text, text, MAX_TEXT);
  n->text[MAX_TEXT] = '\0';

  saveToEEPROM();

  if (pri == 2) {
    /* Urgent: interrupt the current notice immediately. */
    curIdx = queueCount - 1;
    startNoticeDisplay();
    triggerBuzzer();
  }

  bt.println(F("OK"));
}

void removeNotice(uint8_t idx) {
  if (idx >= queueCount) return;
  for (uint8_t i = idx; i < queueCount - 1; i++) {
    queue[i] = queue[i + 1];
  }
  queueCount--;
  if (curIdx >= queueCount && queueCount > 0) curIdx = 0;
}

/* ============================================================
   DISPLAY ENGINE (millis-driven state machine)
   Line 1: category (+ " !!" when urgent), or idle screen.
   Line 2: the message scrolling through a 16-char window,
           1 s pause at the start, 16 blank spaces at the end,
           then the next notice begins.
   All drawing goes through drawLine(), which is a no-op when
   no LCD was detected (the board still accepts notices).
   ============================================================ */
void runDisplay() {
  unsigned long now = millis();

  if (queueCount == 0) {
    if (dispState != ST_IDLE) {
      dispState = ST_IDLE;
      renderIdle();
    }
    digitalWrite(LED_PIN, LOW);
    ledState = false;
    return;
  }

  if (curIdx >= queueCount) curIdx = 0;
  Notice *n = &queue[curIdx];

  if (dispState == ST_PAUSE && now - stateStart >= START_PAUSE_MS) {
    dispState = ST_SCROLL;
    lastStepAt = now;
    scrollPos = 0;
    renderCurrent(n);
  }
  else if (dispState == ST_SCROLL && now - lastStepAt >= scrollInterval) {
    lastStepAt = now;
    scrollPos++;
    if (scrollPos > strlen(n->text)) {
      /* Text fully scrolled out (including the 16-space gap): next notice. */
      curIdx = (curIdx + 1) % queueCount;
      startNoticeDisplay();
    } else {
      renderCurrent(n);
    }
  }

  /* Urgent notices blink the LED while they are being shown. */
  if (n->priority == 2 && dispState != ST_IDLE) {
    if (now - lastLedToggle >= URGENT_LED_TOGGLE_MS) {
      lastLedToggle = now;
      ledState = !ledState;
      digitalWrite(LED_PIN, ledState ? HIGH : LOW);
    }
  } else {
    digitalWrite(LED_PIN, LOW);
    ledState = false;
  }
}

void startNoticeDisplay() {
  curIdx = curIdx % queueCount;
  scrollPos = 0;
  dispState = ST_PAUSE;
  stateStart = millis();
  renderCurrent(&queue[curIdx]);
}

/* Write one padded 16-char string to a row of the LCD. */
void drawLine(uint8_t row, const char *s) {
  if (lcdAddr == 0) return;
  lcd->setCursor(0, row);
  lcd->print(s);
}

/* Draw header (line 1) and the 16-char scroll window (line 2). */
void renderCurrent(Notice *n) {
  /* Line 1: category, with " !!" marker for urgent notices. */
  char line1[17];
  uint8_t pos = 0;
  for (uint8_t i = 0; n->category[i] && pos < 16; i++) line1[pos++] = n->category[i];
  if (n->priority == 2 && pos + 3 <= 16) {
    line1[pos++] = ' '; line1[pos++] = '!'; line1[pos++] = '!';
  }
  while (pos < 16) line1[pos++] = ' ';
  line1[16] = '\0';

  /* Line 2: window over text + trailing blank gap. */
  char line2[17];
  uint8_t len = strlen(n->text);
  for (uint8_t i = 0; i < 16; i++) {
    uint16_t idx = (uint16_t)scrollPos + i;
    line2[i] = (idx < len) ? n->text[idx] : ' ';
  }
  line2[16] = '\0';

  drawLine(0, line1);
  drawLine(1, line2);
}

/* Idle screen: "SandeshAI" and the time (if the website set one). */
void renderIdle() {
  drawLine(0, "SandeshAI       ");
  if (timeSet) {
    char line2[17];
    uint8_t pos = 0;
    for (uint8_t i = 0; i < 5; i++) line2[pos++] = timeStr[i];
    while (pos < 16) line2[pos++] = ' ';
    line2[16] = '\0';
    drawLine(1, line2);
  } else if (lcdAddr != 0) {
    drawLine(1, "                ");
  }
}

/* ============================================================
   BUZZER PATTERN — 3 short beeps, fully non-blocking
   ============================================================ */
void triggerBuzzer() {
  beepCount = BUZZER_BEEPS;
  buzzOn = true;
  buzzTimer = millis();
  digitalWrite(BUZZER_PIN, HIGH);
}

void runBuzzer() {
  if (beepCount == 0) return;
  unsigned long now = millis();
  unsigned long interval = buzzOn ? BUZZER_ON_MS : BUZZER_OFF_MS;
  if (now - buzzTimer >= interval) {
    buzzTimer = now;
    buzzOn = !buzzOn;
    digitalWrite(BUZZER_PIN, buzzOn ? HIGH : LOW);
    if (!buzzOn && beepCount > 0) beepCount--;   // one beep completed
  }
}

/* ============================================================
   EEPROM PERSISTENCE
   The queue, scroll speed and validity marker are stored after
   every change and reloaded on startup, so notices survive a
   power cycle. EEPROM.update avoids unnecessary wear.
   ============================================================ */
void saveToEEPROM() {
  EEPROM.update(EE_MAGIC_ADDR, EE_MAGIC);
  EEPROM.update(EE_COUNT_ADDR, queueCount);
  EEPROM.update(EE_SPEED_LO, scrollInterval & 0xFF);
  EEPROM.update(EE_SPEED_HI, (scrollInterval >> 8) & 0xFF);
  int addr = EE_DATA_ADDR;
  for (uint8_t i = 0; i < queueCount; i++) {
    EEPROM.put(addr, queue[i]);
    addr += sizeof(Notice);
  }
}

void loadFromEEPROM() {
  if (EEPROM.read(EE_MAGIC_ADDR) != EE_MAGIC) return;  // first run: nothing stored
  uint8_t count = EEPROM.read(EE_COUNT_ADDR);
  if (count > MAX_NOTICES) return;                     // corrupt data: start empty

  unsigned int speed = EEPROM.read(EE_SPEED_LO) | ((unsigned int)EEPROM.read(EE_SPEED_HI) << 8);
  scrollInterval = (speed >= 150 && speed <= 800) ? speed : 300;

  int addr = EE_DATA_ADDR;
  for (uint8_t i = 0; i < count; i++) {
    EEPROM.get(addr, queue[i]);
    addr += sizeof(Notice);
    /* Defensive cleanup of stored bytes. */
    queue[i].text[MAX_TEXT] = '\0';
    queue[i].category[7] = '\0';
    if (queue[i].priority > 2) queue[i].priority = 0;
    if (queue[i].text[0] == '\0') { queue[i].text[0] = ' '; queue[i].text[1] = '\0'; }
  }
  queueCount = count;
}
