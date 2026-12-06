/* Diagnostics section: health overview, sensors, RS-485 network, faults, errors. */

let diagnosticsGeneration = 0;
let diagnosticsDispose = () => {};
const DIAGNOSTICS_TTL = 6000;
const diagnosticsFlags = ["store_ready", "configuration_ready", "boot_checks_passed", "run_owned",
  "run_frozen", "run_revoked", "control_suspended", "budget_configured", "budget_known",
  "budget_uncertain", "budget_ready", "inventory_seen", "clock_valid", "recovery_required",
  "recovery_commands_pending", "pending_hazards", "busy", "global_ready", "eligibility_complete", "admission_eligible"];
const diagnosticsZoneFlags = ["exists", "commissioned", "enabled", "configured", "armed", "reachable"];
const diagnosticsDecimal = value => typeof value === "string" && /^(0|[1-9][0-9]*)$/.test(value);

function leaveDiagnostics() {
  ++diagnosticsGeneration;
  diagnosticsDispose();
  diagnosticsDispose = () => {};
}

async function loadDiagnostics() {
  leaveDiagnostics();
  const generation = diagnosticsGeneration;
  const el = document.getElementById("diagnostics-content");
  el.innerHTML = "";
  const ownerPanel = document.createElement("div");
  ownerPanel.className = "panel";
  const legacyPanel = document.createElement("div");
  el.appendChild(ownerPanel); el.appendChild(legacyPanel);
  let disposed = false, sequence = 0, busy = false, expiry, owner = null, readiness = null;
  let mode = "unknown", receivedAt = -Infinity, sourceSample = null, sourceAt = -Infinity;
  let lastSnapshot = state.snapshot;
  const requests = new Set();
  const current = () => !disposed && generation === diagnosticsGeneration;
  // Race the entire JSON read as well as aborting fetch: even a stalled body is bounded.
  const read = async (path, signal) => {
    if (!current() || document.hidden) throw new Error(t("status_unavailable"));
    const request = new AbortController();
    let deadline, rejectRead;
    const cancelled = new Promise((resolve, reject) => { rejectRead = reject; });
    const cancel = () => { request.abort(); rejectRead(new Error(t("status_unavailable"))); };
    requests.add(cancel);
    if (signal) {
      if (signal.aborted) cancel();
      else signal.addEventListener("abort", cancel, { once: true });
    }
    deadline = setTimeout(cancel, 3000);
    try { return await Promise.race([getJson(path, { signal: request.signal }), cancelled]); }
    finally {
      clearTimeout(deadline); requests.delete(cancel);
      if (signal) signal.removeEventListener("abort", cancel);
    }
  };
  const add = (parent, tag, text, className) => {
    const node = document.createElement(tag);
    node.textContent = text;
    if (className) node.className = className;
    parent.appendChild(node);
    return node;
  };
  add(ownerPanel, "h3", t("diagnostics_owner_health"));
  add(ownerPanel, "p", t("diagnostics_owner_notice"));
  const health = add(ownerPanel, "p", t("status_unknown"));
  health.setAttribute("role", "status");
  const metadata = add(ownerPanel, "p", "");
  const label = add(ownerPanel, "label", t("watering_owner_zone"));
  label.className = "field";
  const selection = document.createElement("select");
  selection.setAttribute("aria-label", t("watering_owner_zone"));
  label.appendChild(selection);
  const empty = document.createElement("option");
  empty.value = ""; empty.textContent = t("diagnostics_global_scope"); selection.appendChild(empty);
  selection.value = "";
  const refresh = add(ownerPanel, "button", t("diagnostics_refresh"));
  refresh.type = "button";
  const detail = add(ownerPanel, "div", "");
  const lookupPanel = add(el, "div", "", "panel");
  add(lookupPanel, "h3", t("diagnostics_lookup_title"));
  add(lookupPanel, "p", t("diagnostics_lookup_note"));
  add(lookupPanel, "p", t("history_lookup_note"));
  add(lookupPanel, "p", t("history_isolation_note"));
  const lookupForm = add(lookupPanel, "form", "", "inline-form");
  const lookupLabel = add(lookupForm, "label", t("history_lookup_id"));
  const lookupInput = add(lookupLabel, "input", "");
  lookupInput.type = "text"; lookupInput.inputMode = "numeric"; lookupInput.maxLength = 20;
  lookupInput.id = "diagnostics-lookup-id";
  const lookupButton = add(lookupForm, "button", t("history_lookup_read")); lookupButton.type = "submit";
  const lookupNotice = add(lookupPanel, "p", ""); lookupNotice.setAttribute("role", "status");
  const lookupResult = add(lookupPanel, "div", ""); lookupResult.id = "diagnostics-lookup-result";
  let lookupSequence = 0, lookupController = null, lookupOwnerAvailable = false;
  const lookupAvailable = () => current() && !document.hidden && !busy && lookupOwnerAvailable;
  const clearLookup = () => {
    ++lookupSequence;
    if (lookupController) lookupController.abort();
    lookupController = null;
    lookupResult.innerHTML = ""; lookupNotice.textContent = "";
    lookupButton.disabled = !lookupAvailable();
  };
  const lookupOperation = async event => {
    event.preventDefault();
    if (!current() || document.hidden) return;
    clearLookup();
    if (!lookupAvailable()) { lookupNotice.textContent = t("history_lookup_unavailable"); return; }
    const id = lookupInput.value;
    if (!historyUint(id, false)) { lookupNotice.textContent = t("history_lookup_invalid_id"); return; }
    const token = lookupSequence, controller = new AbortController(); lookupController = controller;
    const live = () => current() && !document.hidden && token === lookupSequence &&
      lookupInput.value === id && !controller.signal.aborted;
    lookupButton.disabled = true; lookupNotice.textContent = t("history_lookup_loading");
    const identify = async () => {
      const observed = await read("/operations/authority", controller.signal);
      if (!historyAuthorityValid(observed)) throw new Error(t("history_lookup_unavailable"));
      return observed.identity;
    };
    try {
      const pin = await identify();
      if (!live()) return;
      let data, missing = false;
      try { data = await read("/operations?id=" + id, controller.signal); }
      catch (error) { if (historyRetainedMissing(error)) missing = true; else throw error; }
      if (!live()) return;
      const after = await identify();
      if (!live()) return;
      if (pin !== after) throw new Error(t("history_lookup_changed"));
      if (missing) { lookupNotice.textContent = t("history_lookup_absent"); return; }
      if (!historyRetainedValid(data, id, pin)) throw new Error(t("history_lookup_invalid_evidence"));
      lookupResult.appendChild(renderHistoryRetained(data)); lookupNotice.textContent = t("history_lookup_found");
    } catch (error) {
      if (live()) lookupNotice.textContent = t("history_lookup_unavailable") + ": " + error.message;
    } finally {
      if (current() && token === lookupSequence) {
        lookupController = null; lookupButton.disabled = !lookupAvailable();
        if (document.hidden) clearLookup();
      }
    }
  };
  const lookupVisibility = () => { if (document.hidden) clearLookup(); else lookupButton.disabled = !lookupAvailable(); };
  lookupForm.addEventListener("submit", lookupOperation);
  lookupInput.addEventListener("input", clearLookup); lookupInput.addEventListener("change", clearLookup);
  document.addEventListener("visibilitychange", lookupVisibility);
  const fresh = () => readiness && performance.now() >= receivedAt && performance.now() - receivedAt < DIAGNOSTICS_TTL;
  const update = () => {
    if (!current()) return;
    lookupButton.disabled = !!lookupController || !lookupAvailable();
    const reasons = readiness ? readiness.reasons.concat(readiness.selected_zone ? readiness.selected_zone.reasons : []) : [];
    const inhibited = readiness && (reasons.length || !readiness.global_ready || !readiness.run_owned ||
      readiness.run_frozen || readiness.run_revoked || readiness.control_suspended ||
      readiness.recovery_required || readiness.recovery_commands_pending || readiness.pending_hazards || readiness.busy ||
      readiness.budget_uncertain || ["store_ready", "configuration_ready", "boot_checks_passed", "budget_configured",
        "budget_known", "budget_ready", "inventory_seen"].some(key => !readiness[key]) ||
      (readiness.selected_zone && diagnosticsZoneFlags.some(key => !readiness.selected_zone[key])));
    const complete = fresh() && owner.ready && readiness.eligibility_complete && readiness.admission_eligible && !inhibited;
    const key = mode === "legacy" ? "diagnostics_legacy_health" : !fresh() ? "diagnostics_owner_unavailable" :
      inhibited ? "watering_readiness_inhibited" : complete ? "status_ok" : "watering_readiness_unknown";
    health.textContent = t(key);
    health.className = !fresh() || mode === "legacy" ? "" : inhibited ? "status-warn" : complete ? "status-ok" : "";
    metadata.textContent = (owner ? "available=" + owner.available + " | ready=" + owner.ready + " | durable=" + owner.durable +
      " | revision=" + owner.revision + " | effective_revision=" + owner.effective_revision : "") +
      (readiness ? " | observed_at_us=" + readiness.observed_at_us + " | effective_revision=" + readiness.effective_revision : "");
    detail.innerHTML = "";
    if (readiness) {
      add(detail, "h4", t("diagnostics_global_scope"));
      add(detail, "p", diagnosticsFlags.map(key => key + "=" + readiness[key]).join(" | ") +
        " | store_status=" + readiness.store_status + " | inventory_ul=" + readiness.inventory_ul);
      if (readiness.selected_zone) {
        add(detail, "h4", t("watering_owner_zone") + ": " + readiness.selected_zone.zone_id);
        add(detail, "p", diagnosticsZoneFlags.map(key => key + "=" + readiness.selected_zone[key]).join(" | "));
      }
      const list = add(detail, "ul", "");
      reasons.forEach(reason => add(list, "li", reason.scope + ": " + reason.code + (reason.impact ? " [" + reason.impact + "]" : "")));
    }
  };
  const refreshOwner = async () => {
    if (!current() || document.hidden) return;
    const seq = ++sequence, selected = selection.value, acquiredAt = performance.now();
    lookupOwnerAvailable = false;
    clearLookup();
    busy = true; receivedAt = -Infinity; readiness = null; clearTimeout(expiry); update();
    try {
      const nextOwner = await read("/config/owner");
      if (!current() || document.hidden || seq !== sequence) return;
      if (!nextOwner || typeof nextOwner.available !== "boolean" || typeof nextOwner.durable !== "boolean") throw new Error("owner");
      if (!nextOwner.available && !nextOwner.durable) { mode = "legacy"; owner = null; readiness = null; return; }
      mode = "owner";
      if (typeof nextOwner.ready !== "boolean" || !diagnosticsDecimal(nextOwner.revision) ||
          !diagnosticsDecimal(nextOwner.effective_revision)) throw new Error("revision");
      owner = nextOwner;
      lookupOwnerAvailable = owner.available;
      const zones = [];
      let offset = 0, total = null;
      do {
        const page = await read("/config/zones" + (offset ? "?offset=" + offset + "&expected_revision=" + owner.revision : ""));
        if (!current() || document.hidden || seq !== sequence || selection.value !== selected) return;
        if (!page || page.revision !== owner.revision || !Array.isArray(page.zones) ||
            !Number.isInteger(page.total) || page.total < 0 || page.total > 36 || page.offset !== offset ||
            (total !== null && page.total !== total) || page.zones.length > 4 ||
            !page.zones.every(zone => zone && diagnosticsDecimal(zone.id) && zone.id !== "0") ||
            (page.next_offset !== null && (!Number.isInteger(page.next_offset) || page.next_offset <= offset ||
              page.next_offset !== offset + page.zones.length || page.next_offset >= page.total))) throw new Error("zones");
        total = page.total;
        zones.push(...page.zones);
        if (zones.length > total) throw new Error("zones");
        offset = page.next_offset;
      } while (offset !== null);
      if (zones.length !== total || new Set(zones.map(zone => zone.id)).size !== zones.length) throw new Error("zones");
      selection.innerHTML = ""; selection.appendChild(empty);
      zones.forEach(zone => {
        const option = document.createElement("option");
        option.value = zone.id; option.textContent = t("watering_owner_zone") + " " + zone.id;
        selection.appendChild(option);
      });
      selection.value = zones.some(zone => zone.id === selected) ? selected : "";
      // A removed selection is not silently replaced by a global response.
      if (selection.value !== selected) throw new Error("selection");
      const snapshot = await read("/control/readiness" + (selected ? "?zone_id=" + encodeURIComponent(selected) : ""));
      if (!current() || document.hidden || seq !== sequence || selection.value !== selected) return;
      const reasonsValid = (list, scope) => Array.isArray(list) && list.every(reason => reason &&
        typeof reason.code === "string" && /^[a-z][a-z0-9_]*$/.test(reason.code) && reason.scope === scope &&
        (reason.impact === undefined || typeof reason.impact === "string"));
      const zone = snapshot && snapshot.selected_zone;
      if (!snapshot || snapshot.readable !== true || !nextOwner.available ||
          snapshot.effective_revision !== owner.revision || owner.effective_revision !== owner.revision ||
          !diagnosticsDecimal(snapshot.observed_at_us) || !diagnosticsDecimal(snapshot.inventory_ul) ||
          !Number.isInteger(snapshot.store_status) || !diagnosticsFlags.every(key => typeof snapshot[key] === "boolean") ||
          !reasonsValid(snapshot.reasons, "global") ||
          (selected ? !zone || zone.zone_id !== selected || !diagnosticsZoneFlags.every(key => typeof zone[key] === "boolean") ||
            !reasonsValid(zone.reasons, "zone") : zone !== null)) throw new Error("readiness");
      const sample = BigInt(snapshot.observed_at_us);
      if (sourceSample !== null && sample < sourceSample) throw new Error("observation");
      if (sample !== sourceSample) { sourceSample = sample; sourceAt = acquiredAt; }
      readiness = snapshot;
      receivedAt = Math.min(acquiredAt, sourceAt);
      expiry = setTimeout(update, Math.max(0, DIAGNOSTICS_TTL - (performance.now() - receivedAt)));
    } catch (e) {
      if (!current() || seq !== sequence) return;
      if (e.status === 404 && !owner && mode === "unknown") mode = "legacy";
      receivedAt = -Infinity;
    } finally {
      if (current() && seq === sequence) { busy = false; update(); }
    }
  };
  selection.addEventListener("change", refreshOwner);
  refresh.addEventListener("click", refreshOwner);
  const unsubscribe = subscribe(() => {
    if (!current() || document.hidden) return;
    if (snapshotFresh() && state.snapshot !== lastSnapshot) {
      lastSnapshot = state.snapshot;
      if (!busy && !fresh()) refreshOwner();
    }
  });
  diagnosticsDispose = () => {
    clearLookup();
    disposed = true; ++sequence; clearTimeout(expiry); unsubscribe();
    requests.forEach(cancel => cancel());
    selection.removeEventListener("change", refreshOwner);
    refresh.removeEventListener("click", refreshOwner);
    lookupForm.removeEventListener("submit", lookupOperation);
    lookupInput.removeEventListener("input", clearLookup); lookupInput.removeEventListener("change", clearLookup);
    document.removeEventListener("visibilitychange", lookupVisibility);
  };
  update();
  const ownerRead = refreshOwner();
  const paths = ["/status", "/devices", "/network", "/history/logs?channel=event&limit=20", "/telemetry/devices"];
  const results = await Promise.allSettled(paths.map(path => read(path)));
  if (!current()) return;
  const data = {};
  ["status", "devices", "network", "events", "telemetryDevices"].forEach((key, index) => {
    data[key] = results[index].status === "fulfilled" ? results[index].value : null;
  });
  renderDiagnostics(legacyPanel, data);
  await ownerRead;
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
  stateLine.textContent = t("diagnostics_legacy_health");
  stateLine.className = degraded ? "status-warn" : "";
  health.appendChild(stateLine);

  const ul = document.createElement("ul");
  for (const d of (data.devices && data.devices.devices) || []) {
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
  if (data.network) renderNetwork(net, data.network);
  else net.appendChild(errorText(t("status_unavailable")));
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
  if (data.events && Array.isArray(data.events.entries)) renderLogList(logs, data.events.entries, { nextCursor: null });
  else logs.appendChild(errorText(t("status_unavailable")));
}

function renderFaultList(el, data) {
  const title = document.createElement("h3");
  title.textContent = t("diagnostics_faults");
  el.appendChild(title);

  const faults = collectFaults(data);
  if (!faults.length) {
    const p = document.createElement("p");
    p.textContent = t(data.network ? "diagnostics_no_reported_faults" : "status_unavailable");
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
