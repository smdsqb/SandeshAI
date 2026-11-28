# SandeshAI — Firebase setup, step by step

Firebase mode is what makes SandeshAI multi-device: a phone or a second
laptop can post notices over the internet, and the admin laptop receives
them live. Without Firebase the site still works, but only between tabs
on the same device (Local mode).

Time needed: about 10 minutes. Everything used here is on Firebase's free
Spark plan.

---

## What you end up with

| Step | Where | What you do |
|---|---|---|
| 1 | console.firebase.google.com | Create a project |
| 2 | Project settings | Register a web app and copy 6 config values |
| 3 | firebase-config.js | Paste the values and commit |
| 4 | Firestore Database | Create the database (test mode) |
| 5 | Firestore Rules | Check the security rules |
| 6 | Vercel | Redeploy and verify |

---

## Step 1 — Create the Firebase project

1. Go to **https://console.firebase.google.com** and sign in with any
   Google account.
2. Click **Create a project** (or **Add project**).
3. Project name: `sandeshai` (any name works).
4. Google Analytics is **not needed** — disable it and click
   **Create project**.

## Step 2 — Register a web app and copy the config

1. On the project home page, click the **web icon** (`</>`) — its label is
   "Web" in the "Get started by adding Firebase to your app" box.
   (If that box does not appear, click the **gear icon → Project
   settings → General**, scroll to "Your apps", and click the web icon.)
2. App nickname: `sandeshai-web`. Do **not** tick "Firebase Hosting".
   Click **Register app**.
3. Firebase shows a `const firebaseConfig = {...}` block. Keep this page
   open — you need these six values:

```
apiKey:            AIzaSy...            (starts with AIzaSy)
authDomain:        sandeshai-xxxx.firebaseapp.com
projectId:         sandeshai-xxxx
storageBucket:     sandeshai-xxxx.appspot.com
messagingSenderId: 123456789012
appId:             1:123456789012:web:abc123...
```

These values are public identifiers, not secrets — embedding them in a
website is Firebase's normal setup. What protects your data are the
Firestore security rules in step 5.

## Step 3 — Paste the values into firebase-config.js

Edit `firebase-config.js` in your repository (on GitHub: open the file,
click the **pencil icon**, edit, **Commit changes** — Vercel redeploys
automatically):

```js
var cfg = {
  apiKey:            "AIzaSy...",                                // paste
  authDomain:        "sandeshai-xxxx.firebaseapp.com",           // paste
  projectId:         "sandeshai-xxxx",                           // paste
  storageBucket:     "sandeshai-xxxx.appspot.com",               // paste
  messagingSenderId: "123456789012",                             // paste
  appId:             "1:123456789012:web:abc123..."              // paste
};
```

`authDomain` is exactly the `authDomain` line Firebase showed you. Only
replace the six values — do not change anything else in the file.

## Step 4 — Create the Firestore database

1. In the Firebase console, left menu: **Build → Firestore Database**.
2. Click **Create database**.
3. Location: choose the one closest to you, e.g. **asia-south1 (Mumbai)**
   for India. It cannot be changed later.
4. Start in **test mode** — click **Next**, then **Enable**. Test mode
   opens the database for 30 days, which is fine for a demo.

## Step 5 — Check the security rules

Open **Firestore Database → Rules**. Test mode installs rules like:

```
rules_version = '2';
service cloud.firestore {
  match /databases/{database}/documents {
    match /{document=**} {
      allow read, write: if request.time < timestamp.date(2026, XX, XX);
    }
  }
}
```

For the workshop this is acceptable. If the demo runs **more than 30
days** after you created the project, either extend the date or replace
the rules with this permanent demo version:

```
rules_version = '2';
service cloud.firestore {
  match /databases/{database}/documents {
    match /notices/{doc} {
      allow read: if true;
      allow create: if true;
      allow update, delete: if false;   // only the console can change/delete
    }
  }
}
```

Click **Publish** after editing. For any real, long-running deployment,
add Firebase Authentication before opening writes to the internet.

## Step 6 — Redeploy and verify

1. If you edited the file locally, push it to GitHub; Vercel redeploys by
   itself. To be sure: Vercel dashboard → your project →
   **Deployments → ⋯ → Redeploy**.
2. Open the deployed site. How to tell which mode is active:
   - **Firebase mode** — post a notice on `post.html`, then open
     `admin.html` in a **different browser or on your phone**. The notice
     appears there without any refresh.
   - **Local mode** — the notice appears only in another tab of the same
     browser. If this happens, `firebase-config.js` still contains a
     `PASTE_` value, or the redeploy has not finished yet.

No code changes are needed anywhere: both pages call the same
`SandeshStore` interface in `app.js`, which switches between
localStorage/BroadcastChannel and Firestore based on the config. The
collection is `notices`; each document stores
`id, original, language, english, category, priority, flagged, status,
createdAt`.

---

## Firebase troubleshooting

| Symptom | Likely cause | Fix |
|---|---|---|
| Notices stay local | `firebase-config.js` still has `PASTE_` values | Redo step 3, commit, redeploy |
| Browser console shows `Missing or insufficient permissions` | Firestore rules block the operation | Republish the rules from step 5 |
| Everything else works, history list is empty after reload | Firestore database was never created | Do step 4 (Local mode has no server to persist to) |
| `authDomain ... web.app` errors in console | `authDomain` pasted incorrectly | Copy the exact `authDomain` value Firebase showed |
| Old notices never load on the phone | Site opened before the redeploy finished | Hard-refresh the page (Ctrl+Shift+R) |

## Disabling Firebase mode again

Put `PASTE_` back at the start of `apiKey` (or revert the file) and
redeploy — the site silently returns to Local mode. Nothing in the
website breaks either way.
