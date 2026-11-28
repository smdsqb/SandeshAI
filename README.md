# SandeshAI — AI-Powered Multilingual Bluetooth Notice Board

**Speak in any language. See it in one.**

SandeshAI is a digital notice board for schools and colleges. Anyone posts a notice by typing or **speaking** in Telugu, Hindi or English. AI (Groq) detects the language, translates the notice to English, shortens it to one clear line of at most 100 characters, and checks it is appropriate. An admin approves the notice, and the laptop sends it over Bluetooth to an **Arduino Uno**, which scrolls it on a **16x2 LCD**. Urgent notices interrupt the display with a buzzer pattern and a flashing LCD backlight, and the board keeps cycling stored notices even if the laptop disconnects.

```
 Phone / Laptop (user)          Laptop (admin)                 Hardware
+--------------------+      +------------------------+      +------------------+
|  post.html         |      |  admin.html            |      | HC-05/HC-06 BT   |
|  type or speak in  | -->  |  approve / edit /      | -->  | Arduino Uno      |
|  Telugu/Hindi/Eng  | API  |  reject notices        | COM  | 16x2 LCD         |
+--------------------+      +------------------------+      | buzzer           |
        Groq AI: translate, shorten, categorize, moderate    +------------------+
```

---

## Table of contents

1. [What you need](#1-what-you-need)
2. [File structure](#2-file-structure)
3. [Getting a free Groq API key](#3-getting-a-free-groq-api-key)
4. [Putting the project on GitHub](#4-putting-the-project-on-github)
5. [Deploying to Vercel](#5-deploying-to-vercel)
6. [Optional: Firebase mode](#6-optional-firebase-mode)
7. [Building the hardware (wiring guide)](#7-building-the-hardware-wiring-guide)
8. [Uploading the firmware with Arduino IDE](#8-uploading-the-firmware-with-arduino-ide)
9. [Pairing Bluetooth and finding the COM port](#9-pairing-bluetooth-and-finding-the-com-port)
10. [Using the website](#10-using-the-website)
11. [5-minute demo script](#11-5-minute-demo-script)
12. [Troubleshooting](#12-troubleshooting)
13. [Serial protocol reference](#13-serial-protocol-reference)
14. [Known limitations](#14-known-limitations)

---

## 1. What you need

**Accounts (all free):**
- A [GitHub](https://github.com) account
- A [Vercel](https://vercel.com) account (sign in with GitHub)
- A [Groq](https://console.groq.com) account (for the free AI API key)

**Hardware:**
- Arduino Uno
- 16x2 LCD **with an I2C backpack** (the small soldered-on module with 4 pins: GND, VCC, SDA, SCL — most kits ship this version; the firmware auto-detects address 0x27 or 0x3F)
- HC-05 or HC-06 Bluetooth module (classic Bluetooth; **BLE modules like HM-10 are NOT supported**)
- Two resistors for the Bluetooth voltage divider: one 1k, one 2k
- Active buzzer, breadboard and jumper wires (LEDs are no longer used — the LCD backlight does the flashing)
- USB cable for the Uno (power + programming)

**Software:**
- [Arduino IDE](https://www.arduino.cc/en/software) on your laptop
- **Google Chrome or Microsoft Edge** on the admin laptop (the Admin Panel needs the Web Serial API; Firefox and Safari cannot connect to the board)

---

## 2. File structure

```
sandeshai/
├── index.html            Landing page
├── post.html             User page: type or speak a notice, preview the AI version
├── admin.html            Admin panel: approve notices, connect to the board, history
├── styles.css            Shared white sketchbook theme
├── app.js                Shared helpers: storage (Local + Firebase), API clients, voice
├── firebase-config.js    OPTIONAL Firebase settings (empty template = Local mode)
├── api/
│   ├── process.js        Serverless function: Groq translate + shorten + moderate
│   └── transcribe.js     Serverless function: Groq speech-to-text
├── firmware/
│   └── SandeshAI.ino     Arduino Uno firmware (I2C LCD)
├── docs/
│   └── FIREBASE_SETUP.md Step-by-step Firebase / Firestore setup
├── vercel.json           Vercel settings (function limits, security headers)
├── package.json          Project metadata for Vercel
└── README.md             This file
```

---

## 3. Getting a free Groq API key

1. Go to **console.groq.com** and sign up / sign in.
2. Open **API Keys** in the left menu and click **Create API Key**.
3. Give it any name (for example `sandeshai`) and copy the key — it starts with `gsk_`. **Copy it now; it is shown only once.**
4. Keep the key private. It will be stored only as an environment variable in Vercel — never in the website code.

The project uses two AI models. Their names are read from the environment variables `GROQ_MODEL` (text) and `GROQ_STT_MODEL` (speech). Sensible defaults are built in (`openai/gpt-oss-120b` for text and `whisper-large-v3` for speech), but **model names change over time — verify the current names in the [Groq documentation](https://console.groq.com/docs/models)** and set the variables accordingly if needed.

---

## 4. Putting the project on GitHub

Everything below is done in the browser — no terminal needed.

**If you received a ZIP of this project:**
1. On GitHub, click the **+** in the top-right corner and choose **New repository**. Name it `sandeshai` and click **Create repository**.
2. On the new empty repository page, click **uploading an existing file**.
3. Drag the project files (keep the `api` and `firmware` folders) into the upload area and click **Commit changes**.

**If this repository already exists in your GitHub account**, you are done — nothing to upload.

Make sure the folder layout on GitHub matches the structure shown above: the two files inside `api/` are what Vercel turns into serverless functions, so they must sit in a folder named exactly `api`.

---

## 5. Deploying to Vercel

`vercel.json` is already included — it raises the timeout of the two API functions (so longer voice clips still finish) and adds standard security headers. You do not need to configure anything for it.

1. Go to **vercel.com** and click **Sign Up / Log In → Continue with GitHub**.
2. Click **Add New → Project**. Find the `sandeshai` repository in the list and click **Import**. (First time only: click **Install** on the GitHub permission popup.)
3. Before clicking Deploy, open the **Environment Variables** section and add these four entries (Name → Value):

   | Name | Value | Required? |
   |---|---|---|
   | `GROQ_API_KEY` | Your `gsk_...` key from section 3 | **Yes** |
   | `GROQ_MODEL` | Text model name, e.g. `openai/gpt-oss-120b` (verify in Groq docs) | No (has a default) |
   | `GROQ_STT_MODEL` | Speech model name, e.g. `whisper-large-v3` (verify in Groq docs) | No (has a default) |
   | `POST_CODE` | Any word/number you choose (e.g. `hello123`). Users must type it on the post page. **Leave this variable out entirely to disable the access code.** | No |

4. Click **Deploy** and wait about a minute.
5. You get a link like `https://sandeshai-xxxx.vercel.app`. Open `your-link/post.html` to post and `your-link/admin.html` to administer.
6. If you change the variables later: Vercel dashboard → your project → **Settings → Environment Variables**, then **Deployments → ... → Redeploy** so the new values take effect.

> **Note:** the free Vercel plan limits each request body to a few megabytes — voice clips of 30 seconds are far below the limit, so just keep recordings short.

---

## 6. Optional: Firebase mode

By default the site runs in **Local mode**: `post.html` and `admin.html` talk to each other via BroadcastChannel + localStorage, which requires both tabs to be open **on the same laptop**. That needs zero setup and works immediately.

**Firebase mode** adds real-time sync through Google Firestore, so a phone or a second laptop can post notices to the admin laptop from anywhere.

1. Go to **console.firebase.google.com** and click **Create project** (any name, e.g. `sandeshai`; Google Analytics can be disabled).
2. In the project, click the **web icon** (`</>`) to register a web app, give it any nickname, and click **Register app**. Firebase shows a config block with values like `apiKey`, `authDomain`, `projectId`, `storageBucket`, `messagingSenderId`, `appId` — keep this page open.
3. In the left menu choose **Build → Firestore Database → Create database**. Pick a location, choose **Start in test mode**, and click **Enable**.
4. Open `firebase-config.js` in your project (on GitHub: click the file, then the pencil **Edit** icon) and replace the `PASTE_...` placeholders with the values from step 2. Commit the change; Vercel redeploys automatically.
5. **Test-mode rules** (fine for a short demo; anyone with your site link can read/write, so tighten them afterwards, e.g. by requiring Firebase Authentication):

   ```
   rules_version = '2';
   service cloud.firestore {
     match /databases/{database}/documents {
       match /notices/{doc} {
         allow read, write: if true;   // DEMO ONLY — tighten after the demo!
       }
     }
   }
   ```

   ⚠️ **Warning:** test-mode rules are open to everyone. They are acceptable only for a short classroom demo. Change `if true` to a proper authenticated rule as soon as the demo is over, or delete the database.

6. In Firebase mode the pages share the same small storage interface (in `app.js`), so nothing else changes: the collection is `notices`, and each document has the fields `id, original, language, english, category, priority, flagged, status, createdAt`.
7. **Full step-by-step instructions — with the exact values to paste, ready-made security rules and a Firebase troubleshooting table — live in [docs/FIREBASE_SETUP.md](docs/FIREBASE_SETUP.md)**. Follow that document if anything above is unclear.

If `firebase-config.js` still contains `PASTE_` values, the site silently stays in Local mode — you cannot break anything by leaving the file untouched.

---

## 7. Building the hardware (wiring guide)

### 7.1 LCD (16x2 with I2C backpack)

The display connects with only four wires through the I2C backpack. Before uploading the firmware, install the **LiquidCrystal I2C** library by Frank de Brabander: Arduino IDE → **Tools → Manage Libraries → search "LiquidCrystal I2C" → Install**.

```
                        ┌──────────────────┐
                        │    ARDUINO UNO   │
  16x2 LCD + I2C        │              A4 ─┼─────────  SDA  (I2C data)
  ┌──────────────┐      │              A5 ─┼─────────  SCL  (I2C clock)
  │ GND ─────────┼──────┼─ GND         D8 ─┼─────────  HC-05/06 TXD (module → Arduino)
  │ VCC ─────────┼──────┼─ 5V          D9 ─┼──[1k]──┬─  HC-05/06 RXD (Arduino → module)
  │ SDA ─────────┼── A4 │              D6 ─┼─ Buzzer+ ┘  (2k from RXD to GND)
  │ SCL ─────────┼── A5 │                  │
  └──────────────┘      └──────────────────┘
```

| Backpack pin | Connect to |
|---|---|
| GND | GND rail |
| VCC | 5V rail |
| SDA | Arduino A4 |
| SCL | Arduino A5 |

At startup the firmware scans the I2C bus and shows the detected address on the self-test screen, e.g. `SandeshAI / LCD I2C 0x27 testing` — it tries `0x27` first (most common) and falls back to `0x3F`. If you see that line, the display wiring is correct.

**Contrast:** the backpack has a small blue potentiometer on the board itself, usually right next to the pin header. No external contrast pot is needed — if characters look faint or appear as black boxes, turn that small potentiometer gently with a screwdriver.

### 7.2 Bluetooth module (HC-05 or HC-06)

| Module pin | Connect to |
|---|---|
| VCC | 5V rail |
| GND | GND rail |
| TXD | Arduino D8 (SoftwareSerial RX) — direct connection |
| RXD | Arduino D9 **through the voltage divider below** |

**Voltage divider (protects the 3.3 V module input from the 5 V Arduino):**

```
 Arduino D9 ──[ 1kΩ ]──●──→ HC-05/HC-06 RXD
                       │
                     [ 2kΩ ]
                       │
                      GND
```

5 V across 1k + 2k gives about 3.3 V at the module RXD. The module TXD → D8 line needs no divider (3.3 V is read as HIGH by the Uno).

- Default module baud rate is 9600 (matches the firmware).
- Typical pairing code is **1234** or **0000**.

### 7.3 Alerts

| Part | Connect to |
|---|---|
| Active buzzer, + (long leg) | Arduino D6 |
| Active buzzer, − | GND |

LEDs are **no longer part of the build** — nothing connects to D7. Urgent notices now flash the LCD backlight instead (handled entirely by the firmware, no wiring needed).

### 7.4 Breadboard power rail tip

Use the two long rails on the side of the breadboard as your power bus: red rail = 5V from the Arduino, blue rail = GND. Wire the Arduino **5V** and **GND** pins to these rails first, then feed the LCD backpack (VCC, GND), the HC-05 and the buzzer from the rails. This keeps the jumper count low and makes wrong connections easy to spot.

### 7.5 Pre-power checklist (do this BEFORE plugging in USB)

1. ✅ 5V and GND are not shorted: 5V goes only to the backpack VCC and HC-05 VCC, plus the buzzer side. GND collects backpack GND, HC-05 GND and buzzer −.
2. ✅ The 1k/2k voltage divider is in place on D9 → HC-05 RXD (a direct 5V line can damage the module).
3. ✅ SDA goes to A4 and SCL to A5 — these pins are fixed on the Uno; swapping them leaves the display blank.
4. ✅ The *LiquidCrystal I2C* library (Frank de Brabander) is installed in the Arduino IDE.
5. ✅ The backpack's on-board contrast potentiometer is set to roughly the middle before first power-up.
6. ✅ HC-05/HC-06 (classic Bluetooth) is used — an HM-10 or other **BLE module will NOT work** with this firmware and this version of the website.

> **Parallel-pin LCD?** If your 16x2 module has no I2C backpack (16 bare pins), solder a PCF8574 I2C backpack module onto it (an inexpensive add-on) — that is what this build assumes. Driving the bare LCD in parallel mode needs a different constructor and six data wires, which this firmware does not use.

---

## 8. Uploading the firmware with Arduino IDE

1. Install the **Arduino IDE** from arduino.cc and open it.
2. Plug the Uno into the laptop with USB. In the IDE choose **Tools → Board → Arduino Uno** and **Tools → Port →** the port that appeared (Windows: `COM x`; macOS: `/dev/cu.usbserial...` or similar).
3. **Disconnect the HC-05 TXD wire from D8 before uploading** if uploads fail — the two chips can share the pin.
4. **File → Open** → select `firmware/SandeshAI.ino`. If the IDE asks to move it into a sketch folder, click **OK**.
5. `SoftwareSerial` and `EEPROM` ship with the IDE. The LCD needs the **LiquidCrystal I2C** library by Frank de Brabander — install it via Tools → Manage Libraries if you have not already (step 7.1).
6. Click the **→ Upload** button and wait for *"Done uploading"*.
7. The LCD shows `SandeshAI / LCD I2C 0x27 testing` (or `0x3F`), then `SandeshAI Ready / Waiting for msg`, and the buzzer gives one short beep. Reconnect the HC-05 TXD wire to D8.

**What the firmware does now (all of it non-blocking, no `delay()` in the loop):**
- **Custom category icons** in the header line: ⚠ warning (urgent), a paper sheet (EXAM), a calendar (EVENT), a sun (HOLIDAY) and a speech bubble (GENERAL/unknown). Priority-2 notices always show the warning icon and the label `URGENT`. The icons are 5 custom characters drawn into the LCD's CGRAM at startup; slot 0 is never used.
- **Sound signatures per category** from the buzzer on D6: GENERAL/unknown = one short beep, EVENT = two short, EXAM = short-then-long, HOLIDAY = three quick, URGENT (or any priority-2 notice) = three long. The pattern plays once when a notice is accepted, and urgent notices also replay it every time they come around in the rotation. The boot self-test keeps a single short beep.
- **Urgent backlight flash**: when an urgent notice starts (on arrival and each rotation), the LCD backlight flashes on/off every 300 ms for the first 8 seconds, then stays steadily ON — also after CLEAR. LEDs are no longer used; nothing connects to D7.
- **Row-change drawing**: an LCD row is only rewritten when its content actually changed.

> If you have no hardware yet, everything on the website still works — the Admin Panel includes an on-screen LCD emulation for exactly this case.

---

## 9. Pairing Bluetooth and finding the COM port

### Windows 10/11

1. Turn on the board (USB or a power bank). The HC-05/HC-06 LED blinks fast when waiting to pair.
2. **Settings → Bluetooth & devices → Add device → Bluetooth.** Choose the module (name like `HC-05`, `HC-06`, `linvor`). If asked for a PIN, enter **1234** (or **0000**).
3. After pairing, Windows creates a serial port: open **Settings → Bluetooth & devices → Devices → More Bluetooth settings → COM ports** (or **Device Manager → Ports (COM & LPT)**). Look for **"Standard Serial over Bluetooth link (COM x)"** — note the OUTGOING COM number, e.g. `COM5`.
4. In the Admin Panel, click **Connect to Board**, and in Chrome's port picker choose that **COM x** entry. Baud rate is handled by the site (9600).
5. The status shows **Connected**, and the "Last reply" box should soon show `PONG` (the site pings the board on connect).

### macOS

1. **System Settings → Bluetooth**, find the module, click **Connect**, enter PIN **1234**/**0000** if asked.
2. The serial device appears as `/dev/tty.HC-05-DevB` (or similar) once paired.
3. In Chrome, click **Connect to Board** and pick the HC-05 entry in the port picker. (Chrome lists Bluetooth serial ports automatically; no drivers are needed.)

---

## 10. Using the website

**Local mode (default, no setup):** open `admin.html` in one tab and `post.html` in a second tab **of the same browser on the same laptop**. Notices posted in the second tab appear instantly in the admin queue. The badge in each page's console log tells you the active mode.

**Posting a notice (post.html):**
1. (Optional) type the access code if the admin set `POST_CODE` in Vercel.
2. Type a notice in Telugu, Hindi or English — or tap the microphone, choose the language, and speak (recording auto-stops after 30 seconds; if recording is unavailable the browser speech engine is used as a fallback).
3. Press **Process with AI**. A preview card shows the detected language, category, priority and the English one-liner (editable, with a character counter).
4. If the AI flags the notice as inappropriate, submission is blocked and a reason is shown.
5. Press **Submit for Approval** — the card then shows the live status: **Pending → Approved → Displayed** (or Rejected/Failed).

**Admin panel (admin.html):**
- **Connect to Board** opens Chrome's port picker and connects at 9600 baud. Status, auto-reconnect attempts, and the last line the Arduino replied with are shown. An explicit warning appears on unsupported browsers.
- **Board status badge** in the page header with four states: **Not connected** (grey), **Checking** (amber, port open but no PONG yet), **Board online** (green, with the round-trip time in ms and “last reply Ns ago”), **Offline** (red). While connected the site sends `PING` every 30 seconds through the same send queue as notices (never overlapping one); if the board misses 2 consecutive heartbeats the badge turns red, a toast appears and auto-reconnect starts.
- **Automatic clock sync**: right after the first successful `PONG` the site sends `TIME|HH:MM` from the laptop's clock, and repeats it every 10 minutes while connected. “Clock synced HH:MM” appears next to the connection status; the manual **Send current time** button still works.
- **Scan to post a notice** card: a QR code that points at `<your site>/post.html`, the URL as text, a **Copy link** button and a **Full screen QR** button for projectors (Escape or click closes it). If the admin page is opened on localhost, `file://` or a private network address, a note asks you to paste the public Vercel address into the **Public site URL** field (saved on the laptop). A status line shows “Cross-device posting: ON (Firebase connected)” in Firebase mode, or an amber warning in Local mode. The landing page links to this card too.
- The **pending queue** shows each notice with Approve / Reject / Edit. **Auto-approve normal priority** (toggle) approves priority-0 notices automatically; urgent notices always need a manual click.
- On approval the notice is sent as `NOTICE|...`, the board must answer `OK` within 3 seconds (one retry), and the notice is marked **Displayed** (or **Failed**).
- **Failed notices** keep the reason: **Board memory full** (`ERR|QUEUE FULL`), **No reply (timeout)**, **Not connected**, or the text of any other `ERR` reply. Each Failed row gets a **Retry** button that re-sends the notice through the normal send queue. On `ERR|QUEUE FULL` a toast offers **Clear Board and retry**.
- The **live board preview** emulates the real 16x2 LCD — header line with the category icon as an emoji (⚠ / 📄 / 📅 / ☀ / 💬), scrolling line, buzzer indicator, and a flashing screen background for urgent notices — so demos work with or without hardware.
- **Control panel:** Test message, Clear Board, scroll-speed slider (`SPEED`), Send current time (`TIME`), and an **Emergency Alert** button that sends an urgent notice immediately.
- **History table** with status filter and **Export as CSV** (now including the failure reason), plus stat cards (total, per language, urgent, rejected).

---

## 11. 5-minute demo script

Perfect for a workshop or classroom. Keep the admin laptop next to the board.

1. **Idle board (30 s).** Power the Uno. The LCD shows `SandeshAI / LCD I2C 0x27 testing`, then `SandeshAI / Waiting for msg` (or the time if set). Open the deployed site: landing page first, then the Admin Panel in the same browser. Mention Local mode: both tabs on one laptop.
2. **A Telugu voice notice (90 s).** Open `post.html` in the second tab. Choose **Telugu**, tap the mic, and speak, e.g. *"రేపు ఉదయం 10 గంటలకు ల్యాబ్ లో ఫిజిక్స్ టెస్ట్ ఉంది"* (physics test in the lab tomorrow at 10 AM). Press **Process with AI** — the crowd sees the Telugu speech become an English one-liner with category EXAM. Press **Submit for Approval**.
3. **A Hindi urgent notice that interrupts (90 s).** In the post tab, choose **Hindi**, and type/speak, e.g. *"आपातकाल: सभी छात्र तुरंत मैदान में जाएं"* (emergency: all students go to the ground immediately). Submit. On the Admin Panel, approve it — the buzzer sounds three long beeps, the LCD backlight flashes for 8 seconds, and line 1 shows the warning icon with `URGENT` while the message interrupts the current scroll. Point out priority 2 always needs manual approval.
4. **Moderation (60 s).** Post something inappropriate (e.g. an insult). Press **Process with AI** — the flag banner appears and **Submit** is blocked. Show the rejection reason.
5. **Disconnect resilience (60 s).** Approve two or three normal notices so the queue has several entries, then click **Disconnect** (or turn Bluetooth off). The board **keeps cycling the stored notices** — explain the EEPROM: unplug the Uno's power and replug it; the notices are still there after reboot.
6. **History and stats (30 s).** Back on the Admin Panel: show the history table, filter by status, press **Export as CSV**, and glance at the stat cards (per-language counts, urgent, rejected).

---

## 12. Troubleshooting

| Symptom | Likely cause | Fix |
|---|---|---|
| LCD is blank | Contrast wrong | Turn the small potentiometer on the I2C backpack gently until characters appear |
| LCD shows the self-test line but nothing else | Display works; waiting for Bluetooth | Proceed to the Bluetooth pairing steps (sections 9–10) |
| LCD never shows anything | Wrong I2C address or SDA/SCL swapped | Confirm SDA → A4, SCL → A5; the firmware tries 0x27 then 0x3F automatically |
| LCD shows boxes/garbled characters | Baud mismatch or power issue | HC-05 must be at 9600 (AT+BAUD4); check the 5V rail |
| Backlight off | Power path | Check backpack VCC/GND; the backlight is driven by the backpack itself |
| Admin Panel says "Web Serial not supported" | Firefox/Safari/mobile | Use Chrome or Edge on a desktop/laptop |
| No ports in the picker | Module not paired | Pair HC-05 in system Bluetooth settings first (PIN 1234/0000) |
| Connect opens but no PONG | Wrong COM port or TXD/RXD swapped | Pick the **outgoing** COM port; check TXD→D8, D9→divider→RXD |
| Board shows **Offline** | Board powered off, Bluetooth out of range, or 2 missed heartbeats (no `PONG` within 3 s twice in a row) | Check the Uno's power and the HC-05 pairing; the site reconnects automatically — or click **Connect to Board** again. If it keeps happening, move the laptop closer to the board |
| Badge stuck on **Checking** | Port open but the board never answers | Wrong COM port or the HC-05 is paired to another device — re-pair and reconnect |
| `ERR\|QUEUE FULL` | Board already stores 5 notices | Send CLEAR or wait for notices to cycle |
| Upload fails in Arduino IDE | HC-05 conflicts on D8 | Unplug HC-05 TXD during upload, reconnect after |
| "GROQ_API_KEY is not set" | Environment variable missing | Add it in Vercel → Settings → Environment Variables, then Redeploy |
| Voice transcription fails | Long clip / no permission | Keep clips under 30 s; allow microphone access; type instead |
| Notices don't sync between devices | Site is in Local mode | Set up `firebase-config.js` (section 6) and redeploy |

---

## 13. Serial protocol reference

Plain text lines ending in `\n`, 9600 baud, website → Arduino:

| Command | Meaning |
|---|---|
| `NOTICE\|<priority 0-2>\|<CATEGORY>\|<text ≤100 chars>` | Add to the queue; priority 2 interrupts immediately |
| `SPEED\|<ms>` | Scroll step time, 150–800 ms |
| `TIME\|<HH:MM>` | Set the idle-screen clock |
| `CLEAR` | Remove all stored notices |
| `PING` | Connectivity check (sent by the site every 30 s as a heartbeat) |

The board replies with exactly one line: `OK`, `ERR|<reason>`, or `PONG`. The website strips `|` characters from notice text before sending; the firmware also rejects or sanitizes malformed lines.

---

## 14. Known limitations

- The Admin Panel's serial connection needs **Chrome/Edge on a desktop OS**; phones cannot send to the board.
- Local mode syncs only tabs **on the same device**; cross-device posting needs Firebase mode.
- The LCD is text-only: plain ASCII, one sentence, max 100 characters — the AI enforces this, and characters outside ASCII are removed.
- The board stores at most **5 notices × 100 characters**; new normal notices are refused with `ERR|QUEUE FULL`, urgent notices replace the oldest one.
- The idle-screen "clock" is set manually via **TIME|HH:MM** — the Uno has no RTC, so the time does not tick and resets to unset after a power cycle (notices themselves survive in EEPROM).
- Hardware scroll speed is fixed per boot (150–800 ms) and stored in EEPROM; the website's slider changes it live.
- BLE modules (HM-10 and friends) are **not supported** in this version; use HC-05/HC-06.
- Free-tier rate limits on Groq/Vercel can occasionally return "service busy" errors — retry after a few seconds.
- Firebase test-mode security rules are open on purpose for demos; tighten them before real use.
- Model names (`GROQ_MODEL`, `GROQ_STT_MODEL`) should be verified against current Groq documentation, as names change over time.
