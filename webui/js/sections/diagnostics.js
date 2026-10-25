/* Diagnostics section: health overview, check-run controls + report, error logs. */

let diagnosticsRun = null;

async function loadDiagnostics() {
  const el = document.getElementById("diagnostics-content");
  try {
    const [status, devices, checkrun, events, telemetryDevices] = await Promise.all([
      getJson("/status"),
      getJson("/devices"),
      getJson("/check-runs"),
      getJson("/history/logs?channel=event&limit=20"),
      getJson("/telemetry/devices"),
    ]);
    diagnosticsRun = checkrun;
    setState({ checkrun: checkrun, devices: devices });
    renderDiagnostics(el, { status, devices, checkrun, events, telemetryDevices });
  } catch (e) {
    el.innerHTML = "";
    el.appendChild(errorText(e));
  }
}

function renderDiagnostics(el, data) {
  el.innerHTML = "";

  /* Health overview. */
  const health = document.createElement("div");
  health.className = "panel";
  const healthTitle = document.createElement("h3");
  healthTitle.textContent = t("diagnostics_health");
  health.appendChild(healthTitle);
  const degraded = data.status && data.status.degraded === true;
  const stateLine = document.createElement("p");
  stateLine.textContent = t("status_" + (degraded ? "warn" : "ok"));
  stateLine.className = degraded ? "status-warn" : "status-ok";
  health.appendChild(stateLine);

  const ul = document.createElement("ul");
  for (const d of data.devices.devices || []) {
    const li = document.createElement("li");
    li.textContent = d.id + ": " + (d.online ? t("status_online") : t("status_offline"));
    li.className = d.online ? "status-ok" : "status-warn";
    ul.appendChild(li);
  }
  health.appendChild(ul);
  el.appendChild(health);

  /* Per-device sensor readings. */
  const sensors = document.createElement("div");
  sensors.className = "panel";
  const sensorsTitle = document.createElement("h3");
  sensorsTitle.textContent = t("diagnostics_sensors");
  sensors.appendChild(sensorsTitle);
  const sensorList = document.createElement("ul");
  for (const vc of (data.telemetryDevices && data.telemetryDevices.devices) || []) {
    const li = document.createElement("li");
    const parts = [
      vc.serial,
      t("sensor_light") + ": " + (vc.valid && vc.valid.light ? vc.light_lux + " lx" : t("status_unavailable")),
      t("sensor_temp") + ": " + (vc.valid && vc.valid.temp ? (vc.temp_mc / 1000).toFixed(2) + " \u00b0C" : t("status_unavailable")),
      t("sensor_moisture") + ": " + (vc.valid && vc.valid.moisture ? vc.moisture_pct + "%" : t("status_unavailable")),
      t("sensor_pressure") + ": " + (vc.valid && vc.valid.pressure ? vc.pressure_pa + " Pa" : t("status_unavailable")),
    ];
    li.textContent = parts.join(" \u2014 ");
    sensorList.appendChild(li);
  }
  if (!(data.telemetryDevices && data.telemetryDevices.devices || []).length) {
    const empty = document.createElement("li");
    empty.textContent = t("log_no_entries");
    sensorList.appendChild(empty);
  }
  sensors.appendChild(sensorList);
  el.appendChild(sensors);

  /* Check-run controls. */
  const run = document.createElement("div");
  run.className = "panel";
  const runTitle = document.createElement("h3");
  runTitle.textContent = t("diagnostics_check_run");
  run.appendChild(runTitle);

  const form = document.createElement("form");
  const idsLabel = document.createElement("label");
  idsLabel.textContent = t("diagnostics_check_ids");
  const idsInput = document.createElement("input");
  idsInput.type = "text";
  idsInput.value = "1,2,3";
  const startBtn = document.createElement("button");
  startBtn.type = "submit";
  startBtn.textContent = t("diagnostics_start");
  const cancelBtn = document.createElement("button");
  cancelBtn.type = "button";
  cancelBtn.textContent = t("diagnostics_cancel");
  form.appendChild(idsLabel);
  form.appendChild(idsInput);
  form.appendChild(startBtn);
  form.appendChild(cancelBtn);
  run.appendChild(form);

  const report = document.createElement("div");
  report.className = "check-report";
  run.appendChild(report);

  form.addEventListener("submit", (ev) => {
    ev.preventDefault();
    const ids = idsInput.value.split(",")
      .map((s) => parseInt(s.trim(), 10))
      .filter((n) => !isNaN(n));
    startCheckRun(ids, report);
  });
  cancelBtn.addEventListener("click", () => cancelCheckRun(report));

  renderCheckReport(report, data.checkrun);
  el.appendChild(run);

  /* Error logs. */
  const logs = document.createElement("div");
  logs.className = "panel";
  const logsTitle = document.createElement("h3");
  logsTitle.textContent = t("diagnostics_error_logs");
  logs.appendChild(logsTitle);
  el.appendChild(logs);
  renderLogList(logs, data.events.entries || [], { nextCursor: null });
}

async function startCheckRun(ids, report) {
  try {
    await postJson("/check-runs", { checks: ids });
    await loadDiagnostics();
  } catch (e) {
    report.textContent = String(e.message).indexOf("409") >= 0
      ? "BUSY" : t("status_unreachable") + ": " + e.message;
  }
}

async function cancelCheckRun(report) {
  try {
    await postJson("/check-runs/cancel", {});
    await loadDiagnostics();
  } catch (e) {
    report.textContent = String(e.message).indexOf("409") >= 0
      ? "BUSY" : t("status_unreachable") + ": " + e.message;
  }
}

function renderCheckReport(el, checkrun) {
  el.innerHTML = "";
  const dl = document.createElement("dl");
  appendKv(dl, t("diagnostics_status"), checkrun.status);
  appendKv(dl, "run_id", checkrun.run_id);
  appendKv(dl, t("diagnostics_planned"),
    (checkrun.planned || []).map((n) => String(n)).join(", "));
  const results = (checkrun.results || []).map((r) =>
    "id " + r.id + ": " + (r.pass ? "PASS" : "FAIL")
      + (r.skipped ? " (skipped)" : "")
      + (r.supported ? "" : " (unsupported)")).join("; ");
  appendKv(dl, t("diagnostics_results"), results || "\u2014");
  el.appendChild(dl);
}

function appendKv(dl, key, value) {
  const dt = document.createElement("dt");
  dt.textContent = key;
  const dd = document.createElement("dd");
  dd.textContent = value == null ? "\u2014" : String(value);
  dl.appendChild(dt);
  dl.appendChild(dd);
}
