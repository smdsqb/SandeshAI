/* ============================================================
   SandeshAI — /api/process (Vercel serverless function)

   POST { text, accessCode }
   -> { language, original, english, short_text, category,
        priority, flagged, flag_reason }

   The Groq API key lives ONLY in the environment variable
   GROQ_API_KEY — it is never exposed to the browser.
   ============================================================ */

const GROQ_CHAT_URL = "https://api.groq.com/openai/v1/chat/completions";

const CATEGORIES = ["EXAM", "EVENT", "URGENT", "HOLIDAY", "GENERAL"];
const LANGUAGES = ["te", "hi", "en"];
const MAX_INPUT = 2000;
const MAX_OUTPUT = 100;

const SYSTEM_PROMPT = [
  "You are the AI backend for SandeshAI, a digital notice board used by schools and colleges in India.",
  "You receive one notice written in Telugu, Hindi or English and respond with ONLY a JSON object. No markdown, no explanations.",
  "Steps:",
  "1. Detect the language of the notice: \"te\" (Telugu), \"hi\" (Hindi) or \"en\" (English).",
  "2. Translate the notice into natural English if it is not already English.",
  "3. Write ONE clear English sentence of AT MOST 100 characters that keeps every essential detail exactly: names, room numbers, dates, times. Use plain ASCII characters only. No emojis, no special symbols.",
  "4. Choose a category from: EXAM, EVENT, URGENT, HOLIDAY, GENERAL.",
  "5. Choose a priority: 0 = normal, 1 = important, 2 = urgent.",
  "6. Set flagged=true and give a short reason if the text is abusive, hateful, sexual, threatening or spam. Otherwise flagged=false and flag_reason=\"\".",
  "Return exactly this JSON shape:",
  "{\"language\":\"te|hi|en\",\"original\":\"...\",\"english\":\"...\",\"short_text\":\"...\",\"category\":\"...\",\"priority\":0,\"flagged\":false,\"flag_reason\":\"\"}",
  "\"english\" is the full natural English translation. \"short_text\" is the single sentence of at most 100 characters that will be shown on the LCD board."
].join("\n");

module.exports = async function handler(req, res) {
  res.setHeader("Cache-Control", "no-store");

  if (req.method !== "POST") {
    return res.status(405).json({ error: "Use POST for /api/process." });
  }

  const apiKey = process.env.GROQ_API_KEY;
  if (!apiKey) {
    return res.status(500).json({ error: "Server setup error: GROQ_API_KEY is not set in the environment variables." });
  }

  const body = req.body || {};
  const text = typeof body.text === "string" ? body.text.trim() : "";
  const accessCode = typeof body.accessCode === "string" ? body.accessCode : "";

  if (!text) {
    return res.status(400).json({ error: "Please send some notice text in the 'text' field." });
  }
  if (text.length > MAX_INPUT) {
    return res.status(400).json({ error: "The notice is too long. Please keep it under " + MAX_INPUT + " characters." });
  }

  // Optional access code: enforced only when POST_CODE is configured.
  const expectedCode = process.env.POST_CODE;
  if (expectedCode && accessCode !== expectedCode) {
    return res.status(403).json({ error: "Invalid access code. Please ask the admin for the correct code." });
  }

  // Default text model. NOTE: llama-3.3-70b-versatile was decommissioned by
  // Groq on 2026-08-16 (Groq answers HTTP 404 "model_decommissioned"), so the
  // built-in default is openai/gpt-oss-120b. If GROQ_MODEL is set to a retired
  // name, the request automatically retries once with the fallback model.
  const requestedModel = process.env.GROQ_MODEL || "openai/gpt-oss-120b";
  const FALLBACK_MODEL = "openai/gpt-oss-120b";
  const model = requestedModel;
  const controller = new AbortController();
  const timeout = setTimeout(function () { controller.abort(); }, 30000);

  let resp;
  try {
    resp = await groqChat(apiKey, model, text, controller.signal);
    // The model name is gone (e.g. decommissioned like llama-3.3-70b-versatile)
    // -> retry once with the fallback model instead of failing the request.
    if (resp.status === 404 && model !== FALLBACK_MODEL) {
      resp = await groqChat(apiKey, FALLBACK_MODEL, text, controller.signal);
    }
  } catch (err) {
    clearTimeout(timeout);
    const msg = err.name === "AbortError"
      ? "The AI service took too long to respond. Please try again."
      : "Could not reach the AI service. Please try again in a moment.";
    return res.status(502).json({ error: msg });
  }
  clearTimeout(timeout);

  if (resp.status === 429) {
    return res.status(429).json({ error: "The AI service is busy right now. Please wait a few seconds and try again." });
  }
  if (resp.status === 401 || resp.status === 403) {
    return res.status(500).json({ error: "Server setup error: the Groq API key was rejected. Check GROQ_API_KEY." });
  }
  if (!resp.ok) {
    return res.status(502).json({ error: "The AI service returned an unexpected error (HTTP " + resp.status + "). Please try again." });
  }

  let payload;
  try { payload = await resp.json(); }
  catch (err) { return res.status(502).json({ error: "The AI service returned an unreadable response." }); }

  const rawContent = payload && payload.choices && payload.choices[0] && payload.choices[0].message
    ? payload.choices[0].message.content
    : "";

  const parsed = parseModelJson(rawContent);
  if (!parsed) {
    return res.status(502).json({ error: "The AI returned an unexpected format. Please try again." });
  }

  const result = sanitizeResult(parsed, text);
  return res.status(200).json(result);
};

/* Single chat-completions call. gpt-oss models on Groq accept a
   reasoning_effort of low|medium|high; "low" keeps the answer fast. */
function groqChat(apiKey, model, text, signal) {
  const payload = {
    model: model,
    temperature: 0,
    response_format: { type: "json_object" },
    messages: [
      { role: "system", content: SYSTEM_PROMPT },
      { role: "user", content: text }
    ]
  };
  if (model.indexOf("gpt-oss") !== -1) payload.reasoning_effort = "low";
  return fetch(GROQ_CHAT_URL, {
    method: "POST",
    headers: {
      "Authorization": "Bearer " + apiKey,
      "Content-Type": "application/json"
    },
    body: JSON.stringify(payload),
    signal: signal
  });
}

/* Extract the JSON object from the model output, repairing common issues
   such as markdown code fences or stray text around the JSON. */
function parseModelJson(raw) {
  if (!raw || typeof raw !== "string") return null;
  let s = raw.trim();
  s = s.replace(/^```(?:json)?\s*/i, "").replace(/```\s*$/i, "").trim();
  const first = s.indexOf("{");
  const last = s.lastIndexOf("}");
  if (first === -1 || last === -1 || last <= first) return null;
  s = s.slice(first, last + 1);
  try { return JSON.parse(s); }
  catch (e1) {
    // Repair truncated escapes by dropping backslashes, then retry once.
    try { return JSON.parse(s.replace(/\\/g, " ")); }
    catch (e2) { return null; }
  }
}

/* Coerce the model output into safe, validated fields. */
function sanitizeResult(parsed, originalInput) {
  const language = LANGUAGES.indexOf(parsed.language) !== -1
    ? parsed.language
    : guessLanguage(originalInput);

  const original = toSafeString(parsed.original || originalInput, 2000);
  const english = toSafeString(parsed.english, 400);
  let shortText = asciiOnly(toSafeString(parsed.short_text || parsed.english, 400));
  shortText = enforceLimit(shortText, MAX_OUTPUT);

  let category = String(parsed.category || "GENERAL").toUpperCase().trim();
  if (CATEGORIES.indexOf(category) === -1) category = "GENERAL";

  let priority = parseInt(parsed.priority, 10);
  if (isNaN(priority)) priority = 0;
  priority = Math.max(0, Math.min(2, priority));

  const flagged = parsed.flagged === true;
  const flagReason = toSafeString(parsed.flag_reason || "", 300);

  return {
    language: language,
    original: original,
    english: english,
    short_text: shortText,
    category: category,
    priority: priority,
    flagged: flagged,
    flag_reason: flagged ? flagReason : ""
  };
}

function toSafeString(v, max) {
  let s = v === null || v === undefined ? "" : String(v);
  // eslint-disable-next-line no-control-regex
  s = s.replace(/[\u0000-\u0008\u000B-\u001F]/g, " ").replace(/\s+/g, " ").trim();
  return s.length > max ? s.slice(0, max) : s;
}

/* The LCD can only show plain characters: drop everything above ASCII. */
function asciiOnly(s) {
  return s.split("").filter(function (ch) { return ch.charCodeAt(0) >= 32 && ch.charCodeAt(0) <= 126; }).join("");
}

/* Hard-enforce the 100-character board limit, cutting at a word boundary. */
function enforceLimit(s, limit) {
  if (s.length <= limit) return s;
  let cut = s.slice(0, limit);
  const lastSpace = cut.lastIndexOf(" ");
  if (lastSpace > limit * 0.6) cut = cut.slice(0, lastSpace);
  return cut.trim();
}

/* Script-based language guess (same logic as the browser helper). */
function guessLanguage(text) {
  if (!text) return "en";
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
