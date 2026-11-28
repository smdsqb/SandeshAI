# SandeshAI — AI-Powered Multilingual Bluetooth Notice Board

**Speak in any language. See it in one.**

SandeshAI is a digital notice board for schools and colleges. Anyone posts a notice by typing or **speaking** in Telugu, Hindi or English. AI (Groq) detects the language, translates the notice to English, shortens it to one clear line of at most 100 characters, and checks it is appropriate. An admin approves the notice, and the laptop sends it over Bluetooth to an **Arduino Uno**, which scrolls it on a **16x2 LCD**. Urgent notices interrupt the display with a buzzer and a blinking LED, and the board keeps cycling stored notices even if the laptop disconnects.

```
 Phone / Laptop (user)          Laptop (admin)                 Hardware
+--------------------+      +------------------------+      +------------------+
|  post.html         |      |  admin.html            |      | HC-05/HC-06 BT   |
|  type or speak in  | -->  |  approve / edit /      | -->  | Arduino Uno      |
|  Telugu/Hindi/Eng  | API  |  reject notices        | COM  | 16x2 LCD         |
+--------------------+      +------------------------+      | buzzer + LED     |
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
- 16x2 LCD with a 16-pin parallel interface (HD44780, **no I2C backpack** for the standard build)
- HC-05 or HC-06 Bluetooth module (classic Bluetooth; **BLE modules like HM-10 are NOT supported**)
- 10k potentiometer (LCD contrast), two 220 ohm resistors, one 1k resistor, one 2k resistor
- Active buzzer, one LED (any colour), breadboard and jumper wires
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
├── styles.css            Shared dark-blue / orange theme
├── app.js                Shared helpers: storage (Local + Firebase), API clients, voice
├── firebase-config.js    OPTIONAL Firebase settings (empty template = Local mode)
├── api/
│   ├── process.js        Serverless function: Groq translate + shorten + moderate
│   └── transcribe.js     Serverless function: Groq speech-to-text
├── firmware/
│   └── SandeshAI.ino     Arduino Uno firmware
├── package.json          Project metadata for Vercel
└── README.md             This file
```

---

## 3. Getting a free Groq API key

1. Go to **console.groq.com** and sign up / sign in.
2. Open **API Keys** in the left menu and click **Create API Key**.
3. Give it any name (for example `sandeshai`) and copy the key — it starts with `gsk_`. **Copy it now; it is shown only once.**
4. Keep the key private. It will be stored only as an environment variable in Vercel — never in the website code.

The project uses two AI models. Their names are read from the environment variables `GROQ_MODEL` (text) and `GROQ_STT_MODEL` (speech). Sensible defaults are built in (`llama-3.3-70b-versatile` and `whisper-large-v3`), but **model names change over time — verify the current names in the [Groq documentation](https://console.groq.com/docs/models)** and set the variables accordingly if needed.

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

1. Go to **vercel.com** and click **Sign Up / Log In → Continue with GitHub**.
2. Click **Add New → Project**. Find the `sandeshai` repository in the list and click **Import**. (First time only: click **Install** on the GitHub permission popup.)
3. Before clicking Deploy, open the **Environment Variables** section and add these four entries (Name → Value):

   | Name | Value | Required? |
   |---|---|---|
   | `GROQ_API_KEY` | Your `gsk_...` key from section 3 | **Yes** |
   | `GROQ_MODEL` | Text model name, e.g. `llama-3.3-70b-versatile` (verify in Groq docs) | No (has a default) |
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

If `firebase-config.js` still contains `PASTE_` values, the site silently stays in Local mode — you cannot break anything by leaving the file untouched.

---

## 7. Building the hardware (wiring guide)

### 7.1 LCD (16x2, parallel HD44780)

The firmware uses `LiquidCrystal(12, 11, 5, 4, 3, 2)` — wire exactly like this:

```
                       ┌──────────────────┐
   10k pot             │    ARDUINO UNO   │
  ┌───┴───┐            │                  │        HC-05 / HC-06
  │ 5V GND│            │              D8 ─┼─────────  TXD  (module → Arduino)
  └──┤    │            │              D9 ─┼──[1k]──┬─  RXD  (Arduino → module)
     │V0  │            │              D6 ─┼─ Buzzer+ ┘  (2k from RXD to GND)
  LCD ┘    │            │              D7 ─┼─[220]─ LED anode (LED cathode → GND)
```

Text diagram of the LCD side:

```
 Arduino                          16x2 LCD
 D12  ──────────────────────────  pin 4  (RS)
 D11  ──────────────────────────  pin 6  (E)
 D5   ──────────────────────────  pin 11 (D4)
 D4   ──────────────────────────  pin 12 (D5)
 D3   ──────────────────────────  pin 13 (D6)
 D2   ──────────────────────────  pin 14 (D7)
 GND  ──────────────────────────  pin 1 (VSS), pin 5 (RW), pin 16 (K)
 5V   ──[220Ω]──────────────────  pin 15 (A, backlight +)
 5V   ──────────────────────────  pin 2 (VDD)
 pot wiper ─────────────────────  pin 3  (V0, contrast)
```

| LCD pin | Name | Connect to |
|---|---|---|
| 1 | VSS (GND) | GND rail |
| 2 | VDD (+5V) | 5V rail |
| 3 | V0 (contrast) | Middle pin (wiper) of the 10k potentiometer |
| 4 | RS | Arduino D12 |
| 5 | RW | GND (always read/write = write) |
| 6 | E | Arduino D11 |
| 7 | D0 | **Not connected** |
| 8 | D1 | **Not connected** |
| 9 | D2 | **Not connected** |
| 10 | D3 | **Not connected** |
| 11 | D4 | Arduino D5 |
| 12 | D5 | Arduino D4 |
| 13 | D6 | Arduino D3 |
| 14 | D7 | Arduino D2 |
| 15 | A (backlight +) | 5V **through a 220 ohm resistor** |
| 16 | K (backlight −) | GND |

The 10k contrast potentiometer: outer pins to 5V and GND, middle pin (wiper) to LCD pin 3. Turn it slowly until text appears.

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
| LED anode (+, long leg) | Arduino D7 **through a 220 ohm resistor** |
| LED cathode (−) | GND |

### 7.4 Breadboard power rail tip

Use the two long rails on the side of the breadboard as your power bus: red rail = 5V from the Arduino, blue rail = GND. Wire the Arduino **5V** and **GND** pins to these rails first, then feed the LCD (pins 1, 2, 16), the pot, the HC-05 and the buzzer/LED from the rails. This keeps the jumper count low and makes wrong connections easy to spot.

### 7.5 Pre-power checklist (do this BEFORE plugging in USB)

1. ✅ 5V and GND are not shorted: 5V goes only to VDD (pin 2), pot end, HC-05 VCC, resistor to backlight A. GND collects VSS (pin 1), RW (pin 5), K (pin 16), pot end, HC-05 GND, buzzer −, LED cathode.
2. ✅ The 1k/2k voltage divider is in place on D9 → HC-05 RXD (a direct 5V line can damage the module).
3. ✅ The 220 ohm resistors are on the backlight (pin 15) and the LED.
4. ✅ LCD pin 5 (RW) goes to GND, not to 5V.
5. ✅ D0–D3 (LCD pins 7–10) are left unconnected.
6. ✅ The potentiometer is set to roughly the middle before first power-up.
7. ✅ HC-05/HC-06 (classic Bluetooth) is used — an HM-10 or other **BLE module will NOT work** with this firmware and this version of the website.

> **I2C backpack alternative:** if your LCD came with an I2C backpack soldered on, use SDA → A4 and SCL → A5 instead of the six parallel pins, install the *LiquidCrystal I2C* library, and switch the constructor in `SandeshAI.ino` as described in the comment block at the top of the file (address `0x27` or `0x3F`). Everything else (protocol, scrolling, EEPROM) stays identical.

---

## 8. Uploading the firmware with Arduino IDE

1. Install the **Arduino IDE** from arduino.cc and open it.
2. Plug the Uno into the laptop with USB. In the IDE choose **Tools → Board → Arduino Uno** and **Tools → Port →** the port that appeared (Windows: `COM x`; macOS: `/dev/cu.usbserial...` or similar).
3. **Disconnect the HC-05 TXD wire from D8 before uploading** if uploads fail — the two chips can share the pin.
4. **File → Open** → select `firmware/SandeshAI.ino`. If the IDE asks to move it into a sketch folder, click **OK**.
5. All libraries used (`LiquidCrystal`, `SoftwareSerial`, `EEPROM`) ship with the IDE — nothing to install.
6. Click the **→ Upload** button and wait for *"Done uploading"*.
7. The LCD shows `SandeshAI / Self test...`, then `SandeshAI Ready / Waiting for msg`. Reconnect the HC-05 TXD wire to D8.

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
- The **pending queue** shows each notice with Approve / Reject / Edit. **Auto-approve normal priority** (toggle) approves priority-0 notices automatically; urgent notices always need a manual click.
- On approval the notice is sent as `NOTICE|...`, the board must answer `OK` within 3 seconds (one retry), and the notice is marked **Displayed** (or **Failed**).
- The **live board preview** emulates the real 16x2 LCD — header line, scrolling line, urgent buzzer/LED indicators — so demos work with or without hardware.
- **Control panel:** Test message, Clear Board, scroll-speed slider (`SPEED`), Send current time (`TIME`), and an **Emergency Alert** button that sends an urgent notice immediately.
- **History table** with status filter and **Export as CSV**, plus stat cards (total, per language, urgent, rejected).

---

## 11. 5-minute demo script

Perfect for a workshop or classroom. Keep the admin laptop next to the board.

1. **Idle board (30 s).** Power the Uno. The LCD shows `SandeshAI / Self test...`, then `SandeshAI / Waiting for msg` (or the time if set). Open the deployed site: landing page first, then the Admin Panel in the same browser. Mention Local mode: both tabs on one laptop.
2. **A Telugu voice notice (90 s).** Open `post.html` in the second tab. Choose **Telugu**, tap the mic, and speak, e.g. *"రేపు ఉదయం 10 గంటలకు ల్యాబ్ లో ఫిజిక్స్ టెస్ట్ ఉంది"* (physics test in the lab tomorrow at 10 AM). Press **Process with AI** — the crowd sees the Telugu speech become an English one-liner with category EXAM. Press **Submit for Approval**.
3. **A Hindi urgent notice that interrupts (90 s).** In the post tab, choose **Hindi**, and type/speak, e.g. *"आपातकाल: सभी छात्र तुरंत मैदान में जाएं"* (emergency: all students go to the ground immediately). Submit. On the Admin Panel, approve it — the buzzer beeps, the LED blinks, and line 1 shows `URGENT !!` while the message interrupts the current scroll. Point out priority 2 always needs manual approval.
4. **Moderation (60 s).** Post something inappropriate (e.g. an insult). Press **Process with AI** — the flag banner appears and **Submit** is blocked. Show the rejection reason.
5. **Disconnect resilience (60 s).** Approve two or three normal notices so the queue has several entries, then click **Disconnect** (or turn Bluetooth off). The board **keeps cycling the stored notices** — explain the EEPROM: unplug the Uno's power and replug it; the notices are still there after reboot.
6. **History and stats (30 s).** Back on the Admin Panel: show the history table, filter by status, press **Export as CSV**, and glance at the stat cards (per-language counts, urgent, rejected).

---

## 12. Troubleshooting

| Symptom | Likely cause | Fix |
|---|---|---|
| LCD is blank | Contrast wrong | Turn the 10k pot slowly until characters appear |
| LCD shows boxes/garbled characters | Wrong data pins or baud mismatch | Check D12/D11/D5/D4/D3/D2 wiring; HC-05 must be at 9600 (AT+BAUD4) |
| Only line 1 shows blocks | LCD initialized wrong | Power cycle; confirm RW (pin 5) is on GND |
| Backlight off | Missing resistor/path | Check 220 ohm on pin 15 and pin 16 to GND |
| Admin Panel says "Web Serial not supported" | Firefox/Safari/mobile | Use Chrome or Edge on a desktop/laptop |
| No ports in the picker | Module not paired | Pair HC-05 in system Bluetooth settings first (PIN 1234/0000) |
| Connect opens but no PONG | Wrong COM port or TXD/RXD swapped | Pick the **outgoing** COM port; check TXD→D8, D9→divider→RXD |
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
| `PING` | Connectivity check |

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
