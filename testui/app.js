/* Simulator UI: drives the host-only simulator API (S18). */

const API = "http://127.0.0.1:8081/api/v1";

function setStatus(t) { document.getElementById("status-line").textContent = t; }

async function postJson(path, body) {
  const r = await fetch(API + path, {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(body),
  });
  return r.json();
}

async function loadWorld() {
  try {
    const r = await fetch(API + "/world");
    const j = await r.json();
    const dl = document.getElementById("world");
    dl.textContent = "";
    for (const [k, v] of Object.entries(j)) {
      const dt = document.createElement("dt");
      dt.textContent = k;
      const dd = document.createElement("dd");
      dd.textContent = String(v);
      dl.append(dt, dd);
    }
  } catch (e) { setStatus("unreachable: " + e); }
}

async function loadEngine() {
  try {
    const r = await fetch(API + "/engine");
    const j = await r.json();
    const dl = document.getElementById("engine");
    dl.textContent = "";
    for (const [k, v] of Object.entries(j)) {
      const dt = document.createElement("dt");
      dt.textContent = k;
      const dd = document.createElement("dd");
      dd.textContent = String(v);
      dl.append(dt, dd);
    }
  } catch (e) { /* ignore */ }
}

document.getElementById("world-form").addEventListener("submit", async (e) => {
  e.preventDefault();
  const ml = parseInt(document.getElementById("w-add").value, 10);
  await postJson("/world", { tank_add_l: ml });
  loadWorld();
});

document.getElementById("fault-form").addEventListener("submit", async (e) => {
  e.preventDefault();
  const j = await postJson("/faults", {
    scope: parseInt(document.getElementById("f-scope").value, 10),
    id: parseInt(document.getElementById("f-id").value, 10),
    active: document.getElementById("f-active").checked,
  });
  document.getElementById("fault-status").textContent = "active: " + j.active;
});

async function control(action, extra) {
  const body = Object.assign({ action: action }, extra || {});
  await postJson("/control", body);
  loadEngine();
}

document.getElementById("c-pause").onclick = () => control("pause");
document.getElementById("c-resume").onclick = () => control("resume");
document.getElementById("c-step").onclick = () => control("step");
document.getElementById("c-reset").onclick = () => control("reset");

document.getElementById("s-run").addEventListener("click", async () => {
  const j = await postJson("/scenarios/run", {});
  document.getElementById("scenario-status").textContent = "ok: " + j.ok;
});

loadWorld();
loadEngine();
