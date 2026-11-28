/* ============================================================
   SandeshAI — app.js (shared helpers, loaded by every page)

   Contains:
   1. Small DOM / formatting / toast helpers
   2. Language guessing from Unicode script
   3. Board-text cleaning (serial protocol safety)
   4. CSV helpers
   5. SandeshStore — the shared storage interface.
      Two modes with the exact same API:
        - Local mode (default): BroadcastChannel + localStorage,
          so /post.html and /admin.html in two tabs on one laptop
          work together with no setup.
        - Firebase mode: Firestore real-time listeners, enabled
          automatically when firebase-config.js contains valid
          settings.
   6. API clients for /api/process and /api/transcribe
   7. VoiceRecorder (MediaRecorder) and Web Speech fallback
   ============================================================ */

/* ---------------- 1. Tiny helpers ---------------- */

function $(sel, root) { return (root || document).querySelector(sel); }
function $all(sel, root) { return Array.from((root || document).querySelectorAll(sel)); }

function escapeHtml(str) {
  return String(str === null || str === undefined ? "" : str)
    .replace(/&/g, "&amp;")
    .replace(/</g, "&lt;")
    .replace(/>/g, "&gt;")
    .replace(/"/g, "&quot;")
    .replace(/'/g, "&#39;");
}

function fmtTime(ms) {
  try {
    return new Date(ms).toLocaleString(undefined, {
      day: "2-digit", month: "short", hour: "2-digit", minute: "2-digit"
    });
  } catch (e) { return String(ms); }
}

function showToast(message, kind) {
  let holder = $("#toastHolder");
  if (!holder) {
    holder = document.createElement("div");
    holder.id = "toastHolder";
    document.body.appendChild(holder);
  }
  const t = document.createElement("div");
  t.className = "toast toast-" + (kind || "info");
  t.textContent = message;
  holder.appendChild(t);
  setTimeout(function () { t.classList.add("toast-out"); }, 3600);
  setTimeout(function () { t.remove(); }, 4300);
}

/* ---------------- 2. Language helpers ---------------- */

const LANG_NAMES = { te: "Telugu", hi: "Hindi", en: "English" };

function hasScript(text, from, to) {
  for (let i = 0; i < text.length; i++) {
    const code = text.charCodeAt(i);
    if (code >= from && code <= to) return true;
  }
  return false;
}

/* Guess language from Unicode script: Telugu block, Devanagari block, else English. */
function guessLanguage(text) {
  if (hasScript(text, 0x0C00, 0x0C7F)) return "te";
  if (hasScript(text, 0x0900, 0x097F)) return "hi";
  return "en";
}

function langName(code) { return LANG_NAMES[code] || code || "Unknown"; }

/* ---------------- 3. Board-text cleaning ---------------- */

/*
 * The serial protocol uses "|" as a field separator, and the 16x2 LCD
 * can only show plain characters. Strip pipes and control characters,
 * collapse whitespace, and cap at 100 characters.
 */
function cleanBoardText(text, maxLen) {
  const limit = maxLen || 100;
  let out = String(text === null || text === undefined ? "" : text)
    .replace(/\|/g, " ")
    // eslint-disable-next-line no-control-regex
    .replace(/[\u0000-\u001F\u007F]/g, " ")
    .replace(/\s+/g, " ")
    .trim();
  if (out.length > limit) {
    out = out.slice(0, limit);
    // cut back to the last full word so the sentence still reads well
    const lastSpace = out.lastIndexOf(" ");
    if (lastSpace > limit * 0.6) out = out.slice(0, lastSpace);
    out = out.trim();
  }
  return out;
}

/* ---------------- 4. CSV helpers ---------------- */

function csvCell(value) {
  const s = String(value === null || value === undefined ? "" : value);
  return '"' + s.replace(/"/g, '""') + '"';
}

function downloadCsv(filename, headerRow, rows) {
  const lines = [headerRow.map(csvCell).join(",")];
  rows.forEach(function (r) { lines.push(r.map(csvCell).join(",")); });
  const blob = new Blob(["\ufeff" + lines.join("\r\n")], { type: "text/csv;charset=utf-8" });
  const url = URL.createObjectURL(blob);
  const a = document.createElement("a");
  a.href = url;
  a.download = filename;
  document.body.appendChild(a);
  a.click();
  a.remove();
  setTimeout(function () { URL.revokeObjectURL(url); }, 2000);
}

/* ---------------- 5. Storage: SandeshStore ---------------- */

const LOCAL_KEY = "sandeshai.notices.v1";
const NOTICE_STATUSES = ["Pending", "Approved", "Displayed", "Rejected", "Failed"];

const SandeshStore = {
  mode: "local",          // "local" | "firebase"
  db: null,               // Firestore handle in firebase mode
  _notices: [],
  _subs: [],
  _channel: null,

  /* Detect Firebase and fall back to local mode automatically. */
  async init() {
    const cfg = window.SANDESH_FIREBASE_CONFIG;
    if (cfg && cfg.apiKey && cfg.projectId) {
      // firebase-config.js loads the SDK scripts asynchronously; wait a few seconds.
      if (typeof firebase === "undefined") {
        await new Promise(function (resolve) {
          let done = false;
          window.addEventListener("sandesh-firebase-ready", function () {
            if (!done) { done = true; resolve(); }
          });
          setTimeout(function () { if (!done) { done = true; resolve(); } }, 6000);
        });
      }
      if (typeof firebase !== "undefined") {
        try {
          firebase.initializeApp(cfg);
          this.db = firebase.firestore();
          this.mode = "firebase";
        } catch (err) {
          console.error("Firebase init failed, staying in local mode:", err);
          this.mode = "local";
        }
      } else {
        console.warn("Firebase SDK did not load in time, using local mode.");
      }
    }

    if (this.mode === "local") {
      this._notices = this._readLocal();
      if ("BroadcastChannel" in window) {
        const self = this;
        this._channel = new BroadcastChannel("sandeshai-sync");
        this._channel.onmessage = function (ev) {
          if (ev.data && ev.data.type === "notices" && Array.isArray(ev.data.notices)) {
            self._notices = ev.data.notices;
            self._notify();
          }
        };
      }
      // Fallback sync for browsers without BroadcastChannel.
      const self2 = this;
      window.addEventListener("storage", function (ev) {
        if (ev.key === LOCAL_KEY) {
          self2._notices = self2._readLocal();
          self2._notify();
        }
      });
    } else {
      const self3 = this;
      this.db.collection("notices")
        .orderBy("createdAt", "desc")
        .limit(200)
        .onSnapshot(
          function (snap) {
            self3._notices = snap.docs.map(function (d) {
              return Object.assign({ id: d.id }, d.data());
            });
            self3._notify();
          },
          function (err) {
            showToast("Firestore error: " + err.message, "err");
          }
        );
    }
    return this.mode;
  },

  _readLocal() {
    try {
      const raw = localStorage.getItem(LOCAL_KEY);
      const arr = raw ? JSON.parse(raw) : [];
      return Array.isArray(arr) ? arr : [];
    } catch (e) { return []; }
  },

  _writeLocal() {
    try { localStorage.setItem(LOCAL_KEY, JSON.stringify(this._notices)); }
    catch (e) { console.error("localStorage write failed:", e); }
  },

  _saveLocalAndBroadcast() {
    this._writeLocal();
    if (this._channel) {
      this._channel.postMessage({ type: "notices", notices: this._notices });
    }
    this._notify();
  },

  _notify() {
    const snapshot = this._notices.slice();
    this._subs.forEach(function (fn) {
      try { fn(snapshot); } catch (e) { console.error("subscriber error", e); }
    });
  },

  /* Register a listener; it is called immediately with the current list. */
  subscribe(fn) {
    this._subs.push(fn);
    fn(this._notices.slice());
    const self = this;
    return function unsubscribe() {
      self._subs = self._subs.filter(function (x) { return x !== fn; });
    };
  },

  getNotices() { return this._notices.slice(); },

  /* data: { original, language, english, category, priority, flagged, flagReason, status } */
  async addNotice(data) {
    const now = Date.now();
    const notice = {
      id: "n" + now.toString(36) + Math.random().toString(36).slice(2, 7),
      original: data.original || "",
      language: data.language || "en",
      english: data.english || "",
      category: data.category || "GENERAL",
      priority: Number(data.priority) || 0,
      flagged: !!data.flagged,
      flagReason: data.flagReason || "",
      status: data.status || "Pending",
      createdAt: now,
      updatedAt: now
    };
    if (this.mode === "firebase") {
      const copy = Object.assign({}, notice);
      delete copy.id; // Firestore generates the document id
      await this.db.collection("notices").add(copy);
    } else {
      this._notices = [notice].concat(this._notices);
      this._saveLocalAndBroadcast();
    }
    return notice.id;
  },

  async updateNotice(id, patch) {
    const fields = Object.assign({}, patch);
    fields.updatedAt = Date.now();
    if (this.mode === "firebase") {
      await this.db.collection("notices").doc(id).update(fields);
    } else {
      let found = false;
      this._notices = this._notices.map(function (n) {
        if (n.id === id) { found = true; return Object.assign({}, n, fields); }
        return n;
      });
      if (found) this._saveLocalAndBroadcast();
      else console.warn("updateNotice: id not found", id);
    }
  },

  async clearNotices() {
    if (this.mode === "firebase") {
      const snap = await this.db.collection("notices").limit(300).get();
      const batch = this.db.batch();
      snap.forEach(function (d) { batch.delete(d.ref); });
      await batch.commit();
    } else {
      this._notices = [];
      this._saveLocalAndBroadcast();
    }
  }
};

/* ---------------- 6. API clients ---------------- */

async function apiProcess(text, accessCode) {
  let resp;
  try {
    resp = await fetch("/api/process", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ text: text, accessCode: accessCode || "" })
    });
  } catch (e) {
    throw new Error("Network error: could not reach /api/process. Check your internet connection.");
  }
  let data = {};
  try { data = await resp.json(); } catch (e) { /* empty body */ }
  if (!resp.ok) {
    throw new Error(data.error || ("The AI service returned an error (HTTP " + resp.status + ")."));
  }
  return data;
}

async function apiTranscribe(audioBase64, mimeType, language) {
  let resp;
  try {
    resp = await fetch("/api/transcribe", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({
        audioBase64: audioBase64,
        mimeType: mimeType || "audio/webm",
        language: language || ""
      })
    });
  } catch (e) {
    throw new Error("Network error: could not reach /api/transcribe. Check your internet connection.");
  }
  let data = {};
  try { data = await resp.json(); } catch (e) { /* empty body */ }
  if (!resp.ok) {
    throw new Error(data.error || ("Speech service returned an error (HTTP " + resp.status + ")."));
  }
  return data; // { text, language }
}

/* ---------------- 7. Voice input ---------------- */

/*
 * VoiceRecorder wraps MediaRecorder: start(), stop() (returns
 * { base64, mimeType }), automatic stop after maxSeconds, and an
 * onAutoStop callback so the UI can react.
 */
class VoiceRecorder {
  constructor(maxSeconds) {
    this.maxSeconds = maxSeconds || 30;
    this.stream = null;
    this.recorder = null;
    this.chunks = [];
    this.mimeType = "audio/webm";
    this.autoTimer = null;
    this.onAutoStop = null;
    this.recording = false;
  }

  async start() {
    if (!navigator.mediaDevices || !navigator.mediaDevices.getUserMedia) {
      throw new Error("Microphone recording is not supported in this browser.");
    }
    if (!window.MediaRecorder) {
      throw new Error("MediaRecorder is not supported in this browser.");
    }
    const self = this;
    this.stream = await navigator.mediaDevices.getUserMedia({ audio: true });
    let options = {};
    if (MediaRecorder.isTypeSupported("audio/webm")) options.mimeType = "audio/webm";
    else if (MediaRecorder.isTypeSupported("audio/mp4")) options.mimeType = "audio/mp4";
    this.recorder = new MediaRecorder(this.stream, options);
    this.mimeType = this.recorder.mimeType || "audio/webm";
    this.chunks = [];
    this.recorder.ondataavailable = function (ev) {
      if (ev.data && ev.data.size > 0) self.chunks.push(ev.data);
    };
    this.recorder.start();
    this.recording = true;
    this.autoTimer = setTimeout(function () {
      if (self.recording) {
        self.stop().then(function (result) {
          if (self.onAutoStop) self.onAutoStop(result);
        }).catch(function (err) { console.error(err); });
      }
    }, this.maxSeconds * 1000);
  }

  /* Resolves with { base64, mimeType }. */
  stop() {
    const self = this;
    if (!this.recorder || !this.recording) return Promise.resolve(null);
    return new Promise(function (resolve, reject) {
      self.recorder.onstop = function () {
        clearTimeout(self.autoTimer);
        self.recording = false;
        if (self.stream) {
          self.stream.getTracks().forEach(function (t) { t.stop(); });
          self.stream = null;
        }
        const blob = new Blob(self.chunks, { type: self.mimeType });
        if (blob.size === 0) { reject(new Error("Recording was empty. Please try again.")); return; }
        const reader = new FileReader();
        reader.onloadend = function () {
          const dataUrl = reader.result || "";
          const base64 = dataUrl.split(",")[1] || "";
          resolve({ base64: base64, mimeType: self.mimeType });
        };
        reader.onerror = function () { reject(new Error("Could not read the recording.")); };
        reader.readAsDataURL(blob);
      };
      try { self.recorder.stop(); }
      catch (e) { reject(e); }
    });
  }
}

/*
 * Web Speech API fallback (Chrome / Edge). Returns the recognition
 * object so the caller can abort it, or calls onFail if unsupported.
 */
function webSpeechListen(langHint, onResult, onFail) {
  const SR = window.SpeechRecognition || window.webkitSpeechRecognition;
  if (!SR) {
    onFail(new Error("Voice input is not supported in this browser. Please type your notice instead."));
    return null;
  }
  const rec = new SR();
  rec.lang = langHint === "te" ? "te-IN" : langHint === "hi" ? "hi-IN" : "en-IN";
  rec.interimResults = false;
  rec.maxAlternatives = 1;
  rec.onresult = function (ev) {
    const transcript = ev.results && ev.results[0] && ev.results[0][0] ? ev.results[0][0].transcript : "";
    if (transcript) onResult(transcript);
    else onFail(new Error("Speech was not understood. Please try again."));
  };
  rec.onerror = function (ev) {
    const map = {
      "not-allowed": "Microphone permission was denied.",
      "no-speech": "No speech detected. Please try again.",
      "network": "Speech service needs an internet connection."
    };
    onFail(new Error(map[ev.error] || ("Voice input error: " + ev.error)));
  };
  try { rec.start(); } catch (e) { onFail(e); return null; }
  return rec;
}

/* ---------------- Expose globals ---------------- */

window.Sandesh = {
  $: $,
  $all: $all,
  escapeHtml: escapeHtml,
  fmtTime: fmtTime,
  showToast: showToast,
  guessLanguage: guessLanguage,
  langName: langName,
  LANG_NAMES: LANG_NAMES,
  cleanBoardText: cleanBoardText,
  csvCell: csvCell,
  downloadCsv: downloadCsv,
  NOTICE_STATUSES: NOTICE_STATUSES,
  SandeshStore: SandeshStore,
  apiProcess: apiProcess,
  apiTranscribe: apiTranscribe,
  VoiceRecorder: VoiceRecorder,
  webSpeechListen: webSpeechListen
};
