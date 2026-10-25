/* Simulator UI API client (plain globals; loaded first). */

const API = "http://127.0.0.1:8081/api/v1";

/* Shared app state: the last topology snapshot + the current selection. */
const store = {
  topology: null,
  selection: null,
};

function setStatus(t) {
  const el = document.getElementById("status-line");
  if (el) {
    el.textContent = t;
  }
}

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

function report(e) {
  console.error(e);
}
