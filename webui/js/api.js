/* API base and fetch helpers (plain globals; loaded before sections).
 * Relative (same-origin) URL: the UI is served by the same WC listener as the
 * API, so a phone/tablet reaching the host calls the host, not itself. */
const API = "/api/v1";

async function getJson(path) {
  const r = await fetch(API + path);
  if (!r.ok) {
    throw new Error("HTTP " + r.status + " " + (r.statusText || ""));
  }
  return r.json();
}

async function postJson(path, body) {
  const r = await fetch(API + path, {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(body),
  });
  if (!r.ok) {
    throw new Error("HTTP " + r.status + " " + (r.statusText || ""));
  }
  return r.json();
}

/* Return text (for CSV export and non-JSON bodies). */
async function getText(path) {
  const r = await fetch(API + path);
  if (!r.ok) {
    throw new Error("HTTP " + r.status + " " + (r.statusText || ""));
  }
  return r.text();
}

/* Render an error into a <p> (uses t(), defined by i18n.js). */
function errorText(e) {
  const p = document.createElement("p");
  p.className = "error";
  p.textContent = t("status_unreachable") + ": " + (e && e.message ? e.message : e);
  return p;
}

/* Shared best-effort error reporter. */
function report(e) {
  console.error(e);
}
