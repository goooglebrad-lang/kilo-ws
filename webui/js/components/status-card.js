/* StatusCard: overall status, uptime, battery, flow, capacity, environment. */

function renderStatusCard(el, telemetry, environment, status) {
  const recent = at => typeof at === "number" && performance.now() >= at &&
    performance.now() - at < SNAPSHOT_MAX_AGE_MS;
  if (!snapshotFresh() || !recent(state.telemetryReceivedAt)) telemetry = null;
  if (!snapshotFresh() || !recent(state.environmentReceivedAt)) environment = null;
  el.innerHTML = "";
  const card = document.createElement("div");
  card.className = "status-card";

  const health = liveHealth();
  const overall = document.createElement("div");
  overall.className = "status-overall status-" + health;
  overall.textContent = t("status_" + health);
  card.appendChild(overall);

  const uptime = telemetry && typeof telemetry.uptime_s === "number"
    ? formatUptime(telemetry.uptime_s)
    : t("status_unavailable");

  const battery = readingOrUnavailable(telemetry, "battery_pct", "%");
  const flow = readingOrUnavailable(telemetry, "flow_ml_min", " ml/min");
  const capacityPct = readingOrUnavailable(telemetry, "capacity_pct", "%");
  const capacityMl = telemetry && telemetry.valid && telemetry.valid.capacity === true &&
    typeof telemetry.capacity_ml === "number" && Number.isFinite(telemetry.capacity_ml)
    ? formatMl(telemetry.capacity_ml) + " ml"
    : t("status_unavailable");

  const batteryPct = telemetry && telemetry.valid && telemetry.valid.battery
    ? clamp(telemetry.battery_pct, 0, 100) : 0;

  card.appendChild(row(t("uptime"), uptime));
  card.appendChild(row(t("battery"), battery, telemetry && telemetry.valid && telemetry.valid.battery === true
    ? batteryBar(batteryPct) : null));
  card.appendChild(row(t("reserve"), reserveGauge(telemetry)));
  card.appendChild(row(t("flow"), flow));
  card.appendChild(row(t("tank_capacity"), capacityMl));
  card.appendChild(row(t("tank_fullness"), capacityPct));

  /* Environmental gauges from the first online VC. */
  const env = environment || {};
  const pressure = env.pressure_pa != null && env.valid && env.valid.pressure
    ? env.pressure_pa + " Pa" : t("status_unavailable");
  const light = env.light_lux != null && env.valid && env.valid.light
    ? env.light_lux + " lx" : t("status_unavailable");
  const temp = env.temp_mc != null && env.valid && env.valid.temp
    ? (env.temp_mc / 1000).toFixed(1) + " \u00b0C" : t("status_unavailable");
  card.appendChild(row(t("sensor_pressure"), pressure));
  card.appendChild(row(t("sensor_light"), light));
  card.appendChild(row(t("sensor_temp"), temp));

  el.appendChild(card);
}

function reserveGauge(telemetry) {
  /* Reserve battery gauge: WC PSU ACC + battery (draft "7d / 98%"). */
  if (!telemetry || telemetry.battery_pct == null || !telemetry.valid || telemetry.valid.battery !== true) {
    return null;
  }
  const pct = telemetry.valid && telemetry.valid.battery
    ? clamp(telemetry.battery_pct, 0, 100) : 0;
  return batteryBar(pct);
}

function readingOrUnavailable(telemetry, key, suffix) {
  const validity = { battery_pct: "battery", flow_ml_min: "flow", capacity_pct: "capacity" }[key];
  if (!telemetry || !telemetry.valid || telemetry.valid[validity] !== true ||
      typeof telemetry[key] !== "number" || !Number.isFinite(telemetry[key])) {
    return t("status_unavailable");
  }
  return String(telemetry[key]) + suffix;
}

function formatMl(v) {
  return String(v).replace(/\B(?=(\d{3})+(?!\d))/g, " ");
}

function formatUptime(seconds) {
  const days = Math.floor(seconds / 86400);
  if (days > 0) {
    return days + " " + t("days");
  }
  return seconds + " s";
}

function clamp(v, lo, hi) {
  return v < lo ? lo : (v > hi ? hi : v);
}

function row(label, value, extra) {
  const div = document.createElement("div");
  div.className = "kv";
  const lab = document.createElement("span");
  lab.className = "kv-label";
  lab.textContent = label;
  const val = document.createElement("span");
  val.className = "kv-value";
  val.textContent = value;
  div.appendChild(lab);
  div.appendChild(val);
  if (extra) {
    div.appendChild(extra);
  }
  return div;
}

function batteryBar(pct) {
  const wrap = document.createElement("div");
  wrap.className = "bar";
  const fill = document.createElement("div");
  fill.className = "bar-fill";
  fill.style.width = pct + "%";
  wrap.appendChild(fill);
  return wrap;
}
