/* ============================================================
   SandeshAI — /api/transcribe (Vercel serverless function)

   Accepts a short audio recording either as
     POST { audioBase64, mimeType, language }   (JSON, preferred)
   or as multipart/form-data with a "audio" file field.

   Forwards the clip to Groq's speech-to-text endpoint and returns
     { text, language }
   Clips should be under about 30 seconds. Requests with audio
   larger than 15 MB are rejected cleanly.
   ============================================================ */

const GROQ_STT_URL = "https://api.groq.com/openai/v1/audio/transcriptions";
const MAX_AUDIO_BYTES = 15 * 1024 * 1024; // 15 MB safety limit
const DEFAULT_MIME = "audio/webm";

module.exports = async function handler(req, res) {
  res.setHeader("Cache-Control", "no-store");

  if (req.method !== "POST") {
    return res.status(405).json({ error: "Use POST for /api/transcribe." });
  }

  const apiKey = process.env.GROQ_API_KEY;
  if (!apiKey) {
    return res.status(500).json({ error: "Server setup error: GROQ_API_KEY is not set in the environment variables." });
  }

  let audioBuffer = null;
  let mimeType = DEFAULT_MIME;
  let language = "";

  try {
    const contentType = (req.headers && req.headers["content-type"]) || "";

    if (contentType.indexOf("multipart/form-data") !== -1) {
      const raw = await readRawBody(req);
      const parts = parseMultipart(raw, contentType);
      const filePart = parts.find(function (p) {
        return p.name === "audio" || p.name === "file" || !!p.filename;
      });
      const langPart = parts.find(function (p) { return p.name === "language"; });
      if (langPart && langPart.data) language = langPart.data.toString("utf8").trim();
      if (!filePart || !filePart.data || filePart.data.length === 0) {
        return res.status(400).json({ error: "No audio file found in the upload." });
      }
      audioBuffer = filePart.data;
      mimeType = filePart.contentType || DEFAULT_MIME;
    } else {
      // JSON body (Vercel parses it; fall back to manual parsing if needed)
      let body = req.body;
      if (!body || typeof body !== "object") {
        const raw = await readRawBody(req);
        try { body = JSON.parse(raw.toString("utf8")); }
        catch (e) { return res.status(400).json({ error: "Invalid JSON body." }); }
      }
      if (!body || typeof body.audioBase64 !== "string" || body.audioBase64.length === 0) {
        return res.status(400).json({ error: "Please send the recording as audioBase64 (or multipart form data)." });
      }
      if (body.audioBase64.length > MAX_AUDIO_BYTES * 1.4) {
        return res.status(413).json({ error: "The recording is too large. Please keep clips under 30 seconds." });
      }
      const clean = body.audioBase64.replace(/^data:[^,]*,/, "").replace(/\s/g, "");
      audioBuffer = Buffer.from(clean, "base64");
      mimeType = typeof body.mimeType === "string" && body.mimeType ? body.mimeType : DEFAULT_MIME;
      language = typeof body.language === "string" ? body.language.trim() : "";
    }
  } catch (err) {
    return res.status(400).json({ error: "Could not read the uploaded audio: " + err.message });
  }

  if (!audioBuffer || audioBuffer.length === 0) {
    return res.status(400).json({ error: "The audio clip is empty." });
  }
  if (audioBuffer.length > MAX_AUDIO_BYTES) {
    return res.status(413).json({ error: "The recording is too large. Please keep clips under 30 seconds." });
  }

  const model = process.env.GROQ_STT_MODEL || "whisper-large-v3";
  const form = new FormData();
  form.append("file", new Blob([audioBuffer], { type: mimeType }), "audio." + extForMime(mimeType));
  form.append("model", model);
  form.append("response_format", "json");
  if (language === "te" || language === "hi" || language === "en") {
    form.append("language", language);
  }

  const controller = new AbortController();
  const timeout = setTimeout(function () { controller.abort(); }, 45000);

  let resp;
  try {
    resp = await fetch(GROQ_STT_URL, {
      method: "POST",
      headers: { "Authorization": "Bearer " + apiKey },
      body: form,
      signal: controller.signal
    });
  } catch (err) {
    clearTimeout(timeout);
    const msg = err.name === "AbortError"
      ? "The speech service took too long to respond. Please try a shorter clip."
      : "Could not reach the speech service. Please try again in a moment.";
    return res.status(502).json({ error: msg });
  }
  clearTimeout(timeout);

  if (resp.status === 429) {
    return res.status(429).json({ error: "The speech service is busy right now. Please wait a few seconds and try again." });
  }
  if (resp.status === 401 || resp.status === 403) {
    return res.status(500).json({ error: "Server setup error: the Groq API key was rejected. Check GROQ_API_KEY." });
  }
  if (!resp.ok) {
    return res.status(502).json({ error: "The speech service returned an unexpected error (HTTP " + resp.status + ")." });
  }

  let data;
  try { data = await resp.json(); }
  catch (err) { return res.status(502).json({ error: "The speech service returned an unreadable response." }); }

  const text = typeof data.text === "string" ? data.text.trim() : "";
  if (!text) {
    return res.status(200).json({ text: "", language: language || "en" });
  }

  return res.status(200).json({ text: text, language: language || guessLanguage(text) });
};

/* ---------- helpers ---------- */

function readRawBody(req) {
  return new Promise(function (resolve, reject) {
    const chunks = [];
    let size = 0;
    req.on("data", function (c) {
      size += c.length;
      if (size > MAX_AUDIO_BYTES * 2) {
        reject(new Error("Request body too large."));
        req.destroy();
        return;
      }
      chunks.push(c);
    });
    req.on("end", function () { resolve(Buffer.concat(chunks)); });
    req.on("error", reject);
  });
}

/* Minimal multipart/form-data parser: good enough for one audio part. */
function parseMultipart(buffer, contentType) {
  const match = /boundary=(?:"([^"]+)"|([^;]+))/i.exec(contentType || "");
  if (!match) return [];
  const boundary = Buffer.from("--" + (match[1] || match[2]).trim());
  const parts = [];
  let start = buffer.indexOf(boundary);
  while (start !== -1) {
    const next = buffer.indexOf(boundary, start + boundary.length);
    if (next === -1) break;
    let chunkStart = start + boundary.length;
    if (buffer[chunkStart] === 13 && buffer[chunkStart + 1] === 10) chunkStart += 2; // skip \r\n
    const chunkEnd = next - 2; // strip trailing \r\n before the boundary
    if (chunkEnd > chunkStart) {
      const chunk = buffer.slice(chunkStart, chunkEnd);
      const headerEnd = chunk.indexOf("\r\n\r\n");
      if (headerEnd !== -1) {
        const headerText = chunk.slice(0, headerEnd).toString("utf8");
        const nameMatch = /name="([^"]*)"/i.exec(headerText);
        const fileMatch = /filename="([^"]*)"/i.exec(headerText);
        const ctMatch = /content-type:\s*([^\r\n]+)/i.exec(headerText);
        parts.push({
          name: nameMatch ? nameMatch[1] : "",
          filename: fileMatch ? fileMatch[1] : "",
          contentType: ctMatch ? ctMatch[1].trim() : "",
          data: chunk.slice(headerEnd + 4)
        });
      }
    }
    start = next;
  }
  return parts;
}

function extForMime(mime) {
  if (!mime) return "webm";
  if (mime.indexOf("webm") !== -1) return "webm";
  if (mime.indexOf("ogg") !== -1) return "ogg";
  if (mime.indexOf("mp4") !== -1 || mime.indexOf("m4a") !== -1) return "m4a";
  if (mime.indexOf("mpeg") !== -1) return "mp3";
  if (mime.indexOf("wav") !== -1) return "wav";
  return "bin";
}

/* Script-based language guess (same logic as the browser helper). */
function guessLanguage(text) {
  let telugu = false, deva = false;
  for (let i = 0; i < text.length; i++) {
    const c = text.charCodeAt(i);
    if (c >= 0x0C00 && c <= 0x0C7F) telugu = true;
    if (c >= 0x0900 && c <= 0x097F) deva = true;
  }
  if (telugu) return "te";
  if (deva) return "hi";
  return "en";
}
