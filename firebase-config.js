/* ============================================================
   SandeshAI — firebase-config.js (OPTIONAL)

   This file enables "Firebase mode", which lets a phone or a
   second laptop post notices to the admin laptop over the
   internet. Without valid settings below, SandeshAI silently
   stays in Local mode (both tabs on one device), which needs
   no setup at all.

   How to enable Firebase mode:
   1. Create a free project at https://console.firebase.google.com
      (full steps are in README.md, section "Optional: Firebase mode").
   2. In the Firebase console open Project settings, find your
      web app config, and paste the values into the object below.
   3. Enable Cloud Firestore in the console (test mode for demos).
   4. Redeploy the site.

   While the values below still contain "PASTE_", the file does
   nothing and the site uses Local mode.
   ============================================================ */

(function () {
  "use strict";

  var cfg = {
     apiKey: "AIzaSyCFCoKREbR6_UceqVwc6OSuLrpr3ZlpeLc",
     authDomain: "sandeshai-2026.firebaseapp.com",
     projectId: "sandeshai-2026",
     storageBucket: "sandeshai-2026.firebasestorage.app",
     messagingSenderId: "393266934560",
     appId: "1:393266934560:web:d325976e16e6fc70759d45",
     measurementId: "G-E8XCCTRW2G"
  };

  function isValid(c) {
    return c && c.apiKey && c.projectId &&
      c.apiKey.indexOf("PASTE_") === -1 &&
      c.projectId.indexOf("PASTE_") === -1;
  }

  if (!isValid(cfg)) {
    // Template not filled in — stay in Local mode.
    return;
  }

  window.SANDESH_FIREBASE_CONFIG = cfg;

  // Load the Firebase compat SDKs, then tell app.js we are ready.
  var appScript = document.createElement("script");
  appScript.src = "https://www.gstatic.com/firebasejs/10.12.5/firebase-app-compat.js";
  appScript.onload = function () {
    var fsScript = document.createElement("script");
    fsScript.src = "https://www.gstatic.com/firebasejs/10.12.5/firebase-firestore-compat.js";
    fsScript.onload = function () {
      window.dispatchEvent(new Event("sandesh-firebase-ready"));
    };
    document.head.appendChild(fsScript);
  };
  document.head.appendChild(appScript);
})();
