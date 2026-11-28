/* ============================================================
   SandeshAI — Arduino Uno firmware (I2C LCD edition, up to 2 displays)
   ------------------------------------------------------------
   Receives notices over Bluetooth (HC-05 / HC-06 on
   SoftwareSerial) and scrolls them on one or two 16x2 LCDs
   driven through I2C backpacks (PCF8574).

   Wiring (each LCD needs only 4 wires, both share A4/A5):
     LCD backpack VCC -> Arduino 5V
     LCD backpack GND -> Arduino GND
     LCD backpack SDA -> Arduino A4  (BOTH LCDs, parallel)
     LCD backpack SCL -> Arduino A5  (BOTH LCDs, parallel)
   Two displays work only when their backpacks have different
   I2C addresses (0x27 and 0x3F) — the firmware scans for both
   and mirrors the output on every display it finds. The
   backpack has a small contrast potentiometer on board —
   turn it gently until the characters are crisp.

   Serial protocol (plain text lines ending in "\n", 9600 baud)
   — UNCHANGED, fully compatible with the website:
     NOTICE|<priority 0-2>|<CATEGORY>|<text up to 100 chars>
     SPEED|<ms per scroll step, 150-800>
     TIME|<HH:MM>
     CLEAR
     PING
   The board answers one line: OK, ERR|<reason>, or PONG.

   Extras in this version:
   - Five custom 5x8 LCD icons (loaded into CGRAM slots 1-5,
     slot 0 is never used because 0 terminates C strings).
   - A per-category buzzer "sound signature" (non-blocking
     pattern player, PROGMEM patterns) on D6.
   - An urgent notice flashes the LCD BACKLIGHT for its first
     8 seconds (the old blinking LED is removed from the build).

   ESTIMATED RAM IMPACT (Uno has 2048 bytes):
   previous sketch ~1420 B of globals. This version adds two
   17-byte "last drawn line" caches (+34 B) and ~10 B of
   flash/backlight state, while REMOVING the LED state bytes
   and shrinking the old buzzer variables (net about -7 B).
   Estimated total: ~1460 B (about 71%) — safely below the
   75% (1536 B) low-memory warning. All new tables (icons,
   beep patterns) live in PROGMEM, all fixed text uses F(),
   no String class is used anywhere.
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

const uint8_t BUZZER_PIN = 6;           // active buzzer + (LEDs are no longer part of the build)

/* I2C LCDs: up to TWO displays are supported. They must have
   different I2C addresses (0x27 and 0x3F) — both share the same
   A4/A5 wires. Detected and created in setup(). */
LiquidCrystal_I2C* lcds[2] = {0, 0};
uint8_t lcdAddrs[2] = {0, 0};
uint8_t lcdCount = 0;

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
const unsigned long START_PAUSE_MS      = 1000;  // 1 s pause at the start of each loop
const unsigned long URGENT_FLASH_MS     = 8000;  // backlight flashes for the first 8 s
const unsigned long FLASH_TOGGLE_MS     = 300;   // backlight on/off period while flashing

/* ---------- Buzzer sound signatures (PROGMEM, 0 in an ON slot ends the pattern) ---------- */
static const uint8_t PAT_GENERAL[] PROGMEM = {100, 0};                        // one short beep
static const uint8_t PAT_EVENT[]   PROGMEM = {100, 100, 100, 0};              // two short beeps
static const uint8_t PAT_EXAM[]    PROGMEM = {100, 100, 350, 0};              // short then long
static const uint8_t PAT_HOLIDAY[] PROGMEM = {80, 80, 80, 80, 80, 0};         // three quick beeps
static const uint8_t PAT_URGENT[]  PROGMEM = {350, 150, 350, 150, 350, 0};    // three long beeps

/* ---------- Custom LCD icons (PROGMEM, loaded into CGRAM slots 1-5) ---------- */
static const uint8_t ICON_WARNING[8]  PROGMEM = {0x04, 0x0A, 0x0A, 0x15, 0x15, 0x11, 0x1F, 0x00}; // urgent
static const uint8_t ICON_PAPER[8]    PROGMEM = {0x1E, 0x11, 0x15, 0x11, 0x15, 0x11, 0x1F, 0x00}; // exam
static const uint8_t ICON_CALENDAR[8] PROGMEM = {0x0E, 0x1F, 0x11, 0x15, 0x11, 0x15, 0x1F, 0x00}; // event
static const uint8_t ICON_SUN[8]      PROGMEM = {0x04, 0x15, 0x0E, 0x1F, 0x0E, 0x15, 0x04, 0x00}; // holiday
static const uint8_t ICON_BUBBLE[8]   PROGMEM = {0x1F, 0x11, 0x11, 0x1F, 0x04, 0x06, 0x00, 0x00}; // general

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

/* Last drawn rows: drawLine() skips the LCD write when the
   content has not changed (saves I2C time and flicker). */
char lastLine1[17];
char lastLine2[17];

/* ---------- Urgent backlight flash (non-blocking) ---------- */
bool          flashActive = false;
bool          flashLit = true;
unsigned long flashStart = 0;
unsigned long flashToggleAt = 0;

/* ---------- Buzzer pattern player (non-blocking) ---------- */
const uint8_t* buzzPattern = 0;         // pointer into PROGMEM, 0 = idle
uint8_t buzzIdx = 0;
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
  digitalWrite(BUZZER_PIN, LOW);

  bt.begin(9600);                       // HC-05 / HC-06 default baud rate

  /* Detect up to two I2C LCDs (0x27 and 0x3F), then initialise them. */
  Wire.begin();
  const uint8_t PROBE_ADDRS[2] = {0x27, 0x3F};
  for (uint8_t i = 0; i < 2; i++) {
    if (i2cDevicePresent(PROBE_ADDRS[i])) {
      lcdAddrs[lcdCount] = PROBE_ADDRS[i];
      lcds[lcdCount] = new LiquidCrystal_I2C(PROBE_ADDRS[i], 16, 2);
      lcds[lcdCount]->init();
      lcds[lcdCount]->backlight();
      lcds[lcdCount]->clear();
      lcdCount++;
    }
  }

  /* Load the five category icons into CGRAM slots 1..5 of every
     display. Slot 0 is deliberately left untouched: character
     code 0 would terminate C strings in the text buffers. */
  loadIcons();

  /* The row caches start "impossible" so the first draw always
     goes through to the displays. */
  memset(lastLine1, 0xFF, sizeof(lastLine1));
  memset(lastLine2, 0xFF, sizeof(lastLine2));

  /* Startup self-test message. The detected I2C addresses are shown
     so that a wrong wire is immediately visible. */
  if (lcdCount > 0) {
    lcds[0]->setCursor(0, 0);
    lcds[0]->print(F("SandeshAI"));
    lcds[0]->setCursor(0, 1);
    if (lcdCount == 2) {
      lcds[0]->print(F("LCDs 0x"));
      lcds[0]->print(lcdAddrs[0], HEX);
      lcds[0]->print('+');
      lcds[0]->print(lcdAddrs[1], HEX);
      lcds[0]->print(F(" OK"));
    } else {
      lcds[0]->print(F("LCD 0x"));
      lcds[0]->print(lcdAddrs[0], HEX);
      lcds[0]->print(F(" testing"));
    }
    /* Mirror the self-test on the second display too. */
    if (lcdCount == 2) {
      lcds[1]->setCursor(0, 0);
      lcds[1]->print(F("SandeshAI"));
      lcds[1]->setCursor(0, 1);
      lcds[1]->print(F("LCD 0x"));
      lcds[1]->print(lcdAddrs[1], HEX);
      lcds[1]->print(F(" testing"));
    }
  }
  delay(800);                           // the ONLY delay in the whole sketch (setup only)

  loadFromEEPROM();

  if (lcdCount > 0) {
    for (uint8_t i = 0; i < lcdCount; i++) {
      lcds[i]->clear();
      lcds[i]->setCursor(0, 0);
      lcds[i]->print(F("SandeshAI Ready"));
      lcds[i]->setCursor(0, 1);
      lcds[i]->print(queueCount > 0 ? F("Notices loaded") : F("Waiting for msg"));
    }
  }
  delay(1200);

  dispState = ST_IDLE;
  stateStart = millis();
  renderIdle();

  /* Boot self-test: a single short beep. */
  startBuzzerPattern(PAT_GENERAL);
}

/* Probe one I2C address: returns true when a device answers. */
bool i2cDevicePresent(uint8_t addr) {
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}

/* Copy each icon bitmap from PROGMEM and load it into CGRAM.
   createChar needs a RAM buffer, hence the 8-byte local array. */
void loadIcons() {
  uint8_t bmp[8];
  for (uint8_t i = 0; i < lcdCount; i++) {
    memcpy_P(bmp, ICON_WARNING, 8);  lcds[i]->createChar(1, bmp);
    memcpy_P(bmp, ICON_PAPER, 8);    lcds[i]->createChar(2, bmp);
    memcpy_P(bmp, ICON_CALENDAR, 8); lcds[i]->createChar(3, bmp);
    memcpy_P(bmp, ICON_SUN, 8);      lcds[i]->createChar(4, bmp);
    memcpy_P(bmp, ICON_BUBBLE, 8);   lcds[i]->createChar(5, bmp);
  }
}

/* ============================================================
   MAIN LOOP — fully non-blocking
   ============================================================ */
void loop() {
  readBluetooth();
  runBuzzer();
  runBacklight();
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
    stopBacklightFlash();               // backlight always ends up steadily ON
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

  bt.println(F("OK"));

  /* Sound signature just after replying OK. For an urgent notice
     startNoticeDisplay() below plays the urgent pattern (and it
     replays every time the notice comes around in the rotation). */
  if (pri == 2) {
    curIdx = queueCount - 1;
    startNoticeDisplay();
  } else {
    startBuzzerPattern(patternForCategory(n->category, n->priority));
  }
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
   SOUND SIGNATURES (buzzer on D6, non-blocking pattern player)
   Each pattern is a list of alternating ON/OFF durations in
   ms stored in PROGMEM, ending with a 0 in an ON position.
   A new pattern simply replaces one that is still playing.
   ============================================================ */
const uint8_t* patternForCategory(const char *cat, uint8_t priority) {
  if (priority == 2 || strcmp(cat, "URGENT") == 0) return PAT_URGENT;
  if (strcmp(cat, "EVENT") == 0)   return PAT_EVENT;
  if (strcmp(cat, "EXAM") == 0)    return PAT_EXAM;
  if (strcmp(cat, "HOLIDAY") == 0) return PAT_HOLIDAY;
  return PAT_GENERAL;                   // GENERAL and any unknown category
}

void startBuzzerPattern(const uint8_t *pat) {
  buzzPattern = pat;
  buzzIdx = 0;
  buzzOn = true;
  buzzTimer = millis();
  digitalWrite(BUZZER_PIN, HIGH);
}

void runBuzzer() {
  if (!buzzPattern) return;
  unsigned long now = millis();
  if (now - buzzTimer < pgm_read_byte(buzzPattern + buzzIdx)) return;
  buzzTimer = now;
  buzzIdx++;
  uint8_t d = pgm_read_byte(buzzPattern + buzzIdx);
  if (d == 0) {                         // 0 in an ON slot: pattern finished
    digitalWrite(BUZZER_PIN, LOW);
    buzzPattern = 0;
    return;
  }
  buzzOn = !buzzOn;
  digitalWrite(BUZZER_PIN, buzzOn ? HIGH : LOW);
}

/* ============================================================
   URGENT BACKLIGHT FLASH (replaces the old blinking LED)
   While an urgent notice shows, the LCD backlight toggles every
   300 ms for the first 8 seconds, then stays steadily ON.
   ============================================================ */
void setBacklightAll(bool on) {
  for (uint8_t i = 0; i < lcdCount; i++) {
    if (on) lcds[i]->backlight();
    else    lcds[i]->noBacklight();
  }
}

void startUrgentFlash() {
  flashActive = true;
  flashLit = true;
  flashStart = millis();
  flashToggleAt = flashStart;
  setBacklightAll(true);
}

/* Leaves the backlight steadily ON — used by CLEAR, idle and
   the moment an urgent notice finishes. */
void stopBacklightFlash() {
  flashActive = false;
  setBacklightAll(true);
}

void runBacklight() {
  if (!flashActive) return;
  unsigned long now = millis();
  if (now - flashStart >= URGENT_FLASH_MS) {
    stopBacklightFlash();
    return;
  }
  if (now - flashToggleAt >= FLASH_TOGGLE_MS) {
    flashToggleAt = now;
    flashLit = !flashLit;
    setBacklightAll(flashLit);
  }
}

/* ============================================================
   DISPLAY ENGINE (millis-driven state machine)
   Line 1: category icon (custom char 1-5) + category name, or
           the idle screen. Priority 2 always shows the WARNING
           icon and the label URGENT.
   Line 2: the message scrolling through a 16-char window,
           1 s pause at the start, 16 blank spaces at the end,
           then the next notice begins.
   All drawing goes through drawLine(), which keeps a "last
   drawn" copy of each row and skips the LCD write when the
   content did not change (also a no-op when no LCD was found —
   the board still accepts notices).
   ============================================================ */
void runDisplay() {
  unsigned long now = millis();

  if (queueCount == 0) {
    if (dispState != ST_IDLE) {
      dispState = ST_IDLE;
      stopBacklightFlash();
      renderIdle();
    }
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
}

/* Start (or restart) the display of the notice at curIdx.
   Urgent notices flash the backlight and play their sound
   signature every time they start — on arrival and each time
   they come around in the rotation. */
void startNoticeDisplay() {
  curIdx = curIdx % queueCount;
  scrollPos = 0;
  dispState = ST_PAUSE;
  stateStart = millis();
  Notice *n = &queue[curIdx];
  renderCurrent(n);
  if (n->priority == 2) {
    startUrgentFlash();
    startBuzzerPattern(PAT_URGENT);
  } else {
    stopBacklightFlash();               // non-urgent: backlight steadily ON
  }
}

/* Write one padded 16-char string to a row of EVERY detected LCD,
   but only when the content actually changed since last time.
   When no LCD was found, this is a no-op (the board still works). */
void drawLine(uint8_t row, const char *s) {
  char *cache = (row == 0) ? lastLine1 : lastLine2;
  if (strcmp(cache, s) == 0) return;
  strncpy(cache, s, 16);
  cache[16] = '\0';
  for (uint8_t i = 0; i < lcdCount; i++) {
    lcds[i]->setCursor(0, row);
    lcds[i]->print(s);
  }
}

/* Pick the CGRAM slot (1-5) that matches a notice. */
uint8_t iconForCategory(const char *cat, uint8_t priority) {
  if (priority == 2 || strcmp(cat, "URGENT") == 0) return 1;   // WARNING
  if (strcmp(cat, "EXAM") == 0)    return 2;                   // PAPER
  if (strcmp(cat, "EVENT") == 0)   return 3;                   // CALENDAR
  if (strcmp(cat, "HOLIDAY") == 0) return 4;                   // SUN
  return 5;                                                    // BUBBLE (general/unknown)
}

/* Draw header (line 1) and the 16-char scroll window (line 2).
   Header layout: [icon][space][category, max 8][blank][HH:MM]. */
void renderCurrent(Notice *n) {
  char line1[17];
  uint8_t pos = 0;
  line1[pos++] = (char)iconForCategory(n->category, n->priority);
  line1[pos++] = ' ';
  const char *label = (n->priority == 2) ? "URGENT" : n->category;
  for (uint8_t i = 0; i < 8 && label[i]; i++) line1[pos++] = label[i];
  while (pos < 11) line1[pos++] = ' ';          // pad + blank column 10
  if (timeSet) {
    for (uint8_t i = 0; i < 5; i++) line1[11 + i] = timeStr[i];
  } else {
    for (uint8_t i = 11; i < 16; i++) line1[i] = ' ';
  }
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

/* Idle screen: bubble icon + "SandeshAI", time on row 2 (if set). */
void renderIdle() {
  char line1[17];
  line1[0] = (char)5;                   // BUBBLE icon
  line1[1] = ' ';
  const char *name = "SandeshAI";
  uint8_t pos = 2;
  for (uint8_t i = 0; i < 9; i++) line1[pos++] = name[i];
  while (pos < 16) line1[pos++] = ' ';
  line1[16] = '\0';
  drawLine(0, line1);
  if (timeSet) {
    char line2[17];
    uint8_t p = 0;
    for (uint8_t i = 0; i < 5; i++) line2[p++] = timeStr[i];
    while (p < 16) line2[p++] = ' ';
    line2[16] = '\0';
    drawLine(1, line2);
  } else {
    drawLine(1, "                ");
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
