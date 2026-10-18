/* WC product UI: talks to the real /api/v1 endpoints (S17). */

const API = "http://127.0.0.1:8080/api/v1";

function setStatus(text) {
  document.getElementById("status-line").textContent = text;
}

async function loadStatus() {
  try {
    const r = await fetch(API + "/status");
    const j = await r.json();
    const dl = document.getElementById("status");
    dl.textContent = "";
    for (const [k, v] of Object.entries(j)) {
      const dt = document.createElement("dt");
      dt.textContent = k;
      const dd = document.createElement("dd");
      dd.textContent = String(v);
      dl.append(dt, dd);
    }
    setStatus("state: " + j.state);
  } catch (e) {
    setStatus("unreachable: " + e);
  }
}

async function loadDevices() {
  try {
    const r = await fetch(API + "/devices");
    const j = await r.json();
    const ul = document.getElementById("devices");
    ul.textContent = "";
    for (const d of j.devices) {
      const li = document.createElement("li");
      li.textContent = d.id + (d.online ? " (online)" : " (offline)");
      ul.append(li);
    }
  } catch (e) {
    /* ignore */
  }
}

async function startCheckRun(ids) {
  const body = JSON.stringify({ checks: ids });
  const r = await fetch(API + "/check-runs", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: body,
  });
  if (r.status === 409) {
    document.getElementById("check-status").textContent = "BUSY";
    return;
  }
  const j = await r.json();
  document.getElementById("check-status").textContent =
    "run " + j.run_id + ": " + j.status;
}

async function cancelCheckRun() {
  const r = await fetch(API + "/check-runs/cancel", { method: "POST" });
  const j = await r.json();
  document.getElementById("check-status").textContent = j.status;
}

async function loadTelemetry(start, end, bucket) {
  const q = "?start=" + start + "&end=" + end + "&bucket=" + bucket;
  const r = await fetch(API + "/history/telemetry" + q);
  const j = await r.json();
  const tb = document.querySelector("#telemetry-table tbody");
  tb.textContent = "";
  for (const b of j.buckets) {
    const tr = document.createElement("tr");
    for (const k of ["t", "count", "min", "max", "mean", "gaps"]) {
      const td = document.createElement("td");
      td.textContent = String(b[k]);
      tr.append(td);
    }
    tb.append(tr);
  }
}

async function beginUpdate(role, version) {
  const body = JSON.stringify({ role: role, version: version, length: 4, hash: 0 });
  const r = await fetch(API + "/updates/begin", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: body,
  });
  const t = await r.text();
  document.getElementById("update-status").textContent = t;
}

document.getElementById("check-form").addEventListener("submit", (e) => {
  e.preventDefault();
  const ids = document.getElementById("check-ids").value
    .split(",").map((s) => parseInt(s.trim(), 10)).filter((n) => !isNaN(n));
  startCheckRun(ids);
});

document.getElementById("check-cancel").addEventListener("click", cancelCheckRun);

document.getElementById("telemetry-form").addEventListener("submit", (e) => {
  e.preventDefault();
  loadTelemetry(
    document.getElementById("t-start").value,
    document.getElementById("t-end").value,
    document.getElementById("t-bucket").value);
});

document.getElementById("update-form").addEventListener("submit", (e) => {
  e.preventDefault();
  beginUpdate(
    parseInt(document.getElementById("u-role").value, 10),
    parseInt(document.getElementById("u-version").value, 10));
});

function connectSSE() {
  const es = new EventSource(API + "/events");
  es.addEventListener("snapshot", (e) => {
    document.getElementById("status-line").textContent = "snapshot: " + e.data;
  });
  es.onerror = () => {
    es.close();
    setTimeout(connectSSE, 2000); /* resnapshot on reconnect */
  };
}

loadStatus();
loadDevices();
connectSSE();
