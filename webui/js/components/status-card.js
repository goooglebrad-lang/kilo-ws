/* StatusCard: overall status, uptime, battery, flow, capacity, environment. */

function renderStatusCard(el, telemetry, environment, status) {
  const focusedRefresh = document.activeElement && document.activeElement.className === "status-budget-refresh" &&
    typeof el.contains === "function" && el.contains(document.activeElement);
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

  /* Uptime is legacy model data unless the projection explicitly qualifies it. */
  const uptime = telemetry && telemetry.valid && telemetry.valid.uptime === true &&
    typeof telemetry.uptime_s === "number" && Number.isFinite(telemetry.uptime_s) && telemetry.uptime_s >= 0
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
  card.appendChild(row(t("flow"), flow));
  card.appendChild(row(t("tank_capacity"), capacityMl));
  card.appendChild(row(t("tank_fullness"), capacityPct));

  /* Qualified spendable water from the shared ledger, never a LEVEL reading. */
  const budget = currentBudget();
  const ul = budget && budget.spendable_ul;
  let spendable = t("status_unavailable");
  if (budget && budget.tank_known === true) {
    const digits = ul.padStart(4, "0");
    const whole = digits.slice(0, -3).replace(/^0+(?=\d)/, "");
    const fraction = digits.slice(-3).replace(/0+$/, "");
    spendable = formatMl(whole) + (fraction ? "." + fraction : "") + " ml";
    if (budget.uncertain) spendable += " (" + t("status_budget_uncertain") + ")";
  }
  card.appendChild(row(t("status_spendable"), spendable));
  const budgetNote = document.createElement("p");
  budgetNote.textContent = t("status_budget_note");
  card.appendChild(budgetNote);
  const refresh = document.createElement("button");
  refresh.type = "button";
  refresh.className = "status-budget-refresh";
  refresh.textContent = t("status_budget_refresh");
  refresh.setAttribute("aria-disabled", String(!dashboardBudgetCanRefresh()));
  refresh.addEventListener("click", () => { if (dashboardBudgetCanRefresh()) loadDashboardBudget(); });
  card.appendChild(refresh);

  /* Environmental gauges from the first online VC. */
  const env = environment || {};
  const light = env.light_lux != null && env.valid && env.valid.light
    ? env.light_lux + " lx" : t("status_unavailable");
  const temp = env.temp_mc != null && env.valid && env.valid.temp
    ? (env.temp_mc / 1000).toFixed(1) + " \u00b0C" : t("status_unavailable");
  /* The VC telemetry contract provides no trustworthy pressure capability/provenance. */
  card.appendChild(row(t("sensor_light"), light));
  card.appendChild(row(t("sensor_temp"), temp));
  if (environment && typeof environment.serial === "string") {
    const age = state.environmentReceivedAt != null
      ? Math.max(0, Math.round((performance.now() - state.environmentReceivedAt) / 1000)) : null;
    const source = document.createElement("p");
    source.textContent = t("status_env_source") + ": VC " + environment.serial +
      (age !== null ? " \u00b7 " + t("status_env_age") + ": " + age + " s" : "");
    card.appendChild(source);
  } else {
    const source = document.createElement("p");
    source.textContent = t("status_env_none");
    card.appendChild(source);
  }

  el.appendChild(card);
  if (focusedRefresh && !document.hidden && currentRoute() === "dashboard" &&
      (!document.activeElement || document.activeElement === document.body)) refresh.focus();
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
