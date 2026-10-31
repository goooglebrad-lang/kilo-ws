/* Diagnostics section: health overview, sensors, RS-485 network, faults, errors. */

async function loadDiagnostics() {
  const el = document.getElementById("diagnostics-content");
  try {
    const [status, devices, network, events, telemetryDevices] = await Promise.all([
      getJson("/status"),
      getJson("/devices"),
      getJson("/network"),
      getJson("/history/logs?channel=event&limit=20"),
      getJson("/telemetry/devices"),
    ]);
    setState({ devices: devices, network: network });
    renderDiagnostics(el, { status, devices, network, events, telemetryDevices });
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

  /* RS-485 network + link state. */
  const net = document.createElement("div");
  net.className = "panel";
  renderNetwork(net, data.network);
  el.appendChild(net);

  /* Active fault list (WC/PC/VC fault flags). */
  const faults = document.createElement("div");
  faults.className = "panel";
  renderFaultList(faults, data);
  el.appendChild(faults);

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

  /* Error logs. */
  const logs = document.createElement("div");
  logs.className = "panel";
  const logsTitle = document.createElement("h3");
  logsTitle.textContent = t("diagnostics_error_logs");
  logs.appendChild(logsTitle);
  el.appendChild(logs);
  renderLogList(logs, data.events.entries || [], { nextCursor: null });
}

function renderFaultList(el, data) {
  const title = document.createElement("h3");
  title.textContent = t("diagnostics_faults");
  el.appendChild(title);

  const faults = collectFaults(data);
  if (!faults.length) {
    const p = document.createElement("p");
    p.className = "status-ok";
    p.textContent = t("diagnostics_no_faults");
    el.appendChild(p);
    return;
  }
  const ul = document.createElement("ul");
  for (const f of faults) {
    const li = document.createElement("li");
    li.className = "status-err";
    li.textContent = f;
    ul.appendChild(li);
  }
  el.appendChild(ul);
}

function collectFaults(data) {
  const out = [];
  const net = data.network || {};

  if (net.wc_fault_rs485) {
    out.push(t("fault_wc_rs485"));
  }
  for (const pc of net.pcs || []) {
    if (!pc.online) {
      out.push("PC " + pc.serial + ": " + t("status_offline"));
    }
    if (pc.fault_flags) {
      for (const f of pc.fault_flags) {
        out.push("PC " + pc.serial + ": " + t("fault_pc_" + f));
      }
    }
  }
  for (const vc of net.vcs || []) {
    if (!vc.online) {
      out.push("VC " + vc.serial + ": " + t("status_offline"));
    }
    if (vc.fault_flags) {
      for (const f of vc.fault_flags) {
        out.push("VC " + vc.serial + ": " + t("fault_vc_" + f));
      }
    }
  }
  return out;
}
