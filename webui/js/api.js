/* API base and fetch helpers (plain globals; loaded before sections).
 * Relative (same-origin) URL: the UI is served by the same WC listener as the
 * API, so a phone/tablet reaching the host calls the host, not itself. */
const API = "/api/v1";

async function apiResult(r) {
  const body = await r.json().catch(() => null);
  if (!r.ok) {
    const error = new Error("HTTP " + r.status + (body && body.error ? ": " + body.error : (r.statusText ? " " + r.statusText : "")));
    error.status = r.status;
    error.body = body;
    throw error;
  }
  if (body === null) {
    const error = new Error("HTTP " + r.status + ": Invalid JSON response");
    error.status = r.status;
    throw error;
  }
  return body;
}

async function getJson(path, options) {
  const r = await fetch(API + path, options);
  return apiResult(r);
}

async function postJson(path, body, options = {}) {
  const r = await fetch(API + path, {
    ...options,
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(body),
  });
  return apiResult(r);
}

/* Return text (for CSV export and non-JSON bodies). */
async function getText(path) {
  const r = await fetch(API + path);
  if (!r.ok) {
    const error = new Error("HTTP " + r.status + (r.statusText ? " " + r.statusText : ""));
    error.status = r.status;
    throw error;
  }
  return r.text();
}

/* Render an error into a <p> (uses t(), defined by i18n.js). */
function errorText(e) {
  const p = document.createElement("p");
  p.className = "error";
  p.textContent = (e && e.status ? "" : t("status_unreachable") + ": ") + (e && e.message ? e.message : e);
  return p;
}

/* Shared best-effort error reporter. */
function report(e) {
  console.error(e);
}
