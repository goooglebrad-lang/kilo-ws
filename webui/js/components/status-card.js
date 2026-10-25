/* StatusCard: uptime, battery bar, flow, capacity (unavailable -> not 0). */

function renderStatusCard(el, telemetry) {
  const uptime = telemetry && typeof telemetry.uptime_s === "number"
    ? formatUptime(telemetry.uptime_s)
    : t("status_unavailable");

  const battery = readingOrUnavailable(telemetry, "battery_pct", "%");
  const flow = readingOrUnavailable(telemetry, "flow_ml_min", " ml/min");
  const capacityPct = readingOrUnavailable(telemetry, "capacity_pct", "%");
  const capacityMl = telemetry && typeof telemetry.capacity_ml === "number"
    ? formatMl(telemetry.capacity_ml) + " ml"
    : t("status_unavailable");

  const batteryPct = telemetry && telemetry.valid && telemetry.valid.battery
    ? clamp(telemetry.battery_pct, 0, 100) : 0;

  el.innerHTML = "";
  const card = document.createElement("div");
  card.className = "status-card";

  card.appendChild(row(t("uptime"), uptime));
  card.appendChild(row(t("battery"), battery, batteryBar(batteryPct)));
  card.appendChild(row(t("flow"), flow));
  card.appendChild(row(t("tank_capacity"), capacityMl));
  card.appendChild(row(t("tank_fullness"), capacityPct));
  el.appendChild(card);
}

function readingOrUnavailable(telemetry, key, suffix) {
  if (!telemetry || telemetry[key] == null || telemetry[key] === false) {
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
