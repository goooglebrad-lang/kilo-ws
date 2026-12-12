/* Diagnostics section: health overview, sensors, RS-485 network, faults, errors. */

let diagnosticsGeneration = 0;
let diagnosticsDispose = () => {};
let diagnosticsChecksContext = null;
let diagnosticsChecksFocus = null;
const DIAGNOSTICS_TTL = 6000;
const diagnosticsFlags = ["store_ready", "configuration_ready", "boot_checks_passed", "run_owned",
  "run_frozen", "run_revoked", "control_suspended", "budget_configured", "budget_known",
  "budget_uncertain", "budget_ready", "inventory_seen", "clock_valid", "recovery_required",
  "recovery_commands_pending", "pending_hazards", "busy", "global_ready", "eligibility_complete", "admission_eligible"];
const diagnosticsZoneFlags = ["exists", "commissioned", "enabled", "configured", "armed", "reachable"];
const diagnosticsDecimal = value => typeof value === "string" && /^(0|[1-9][0-9]*)$/.test(value);
const diagnosticsAckSources = ["wc", "pc", "vc"];
const diagnosticsAckKey = (source, serial, code) => source + "\u0000" + serial + "\u0000" + code;
const diagnosticsAckSeparate = () => ({ available: false, map: new Map() });
// A cancelled or lost POST can still commit. Keep its key fenced across routes.
const diagnosticsAckUncertain = new Set();
let diagnosticsAckSequence = 0;

function diagnosticsFaultAcks(body) {
  if (!body || typeof body !== "object" || !Array.isArray(body.acks)) return diagnosticsAckSeparate();
  const map = new Map();
  for (const entry of body.acks) {
    if (!entry || typeof entry !== "object" || !diagnosticsAckSources.includes(entry.source) ||
        typeof entry.code !== "string" || entry.code.length < 1 || entry.code.length > 48) return diagnosticsAckSeparate();
    let serial = "";
    if (entry.source === "wc") {
      if (!(entry.serial === undefined || entry.serial === null || entry.serial === "")) return diagnosticsAckSeparate();
    } else {
      if (typeof entry.serial !== "string" || !entry.serial.length) return diagnosticsAckSeparate();
      serial = entry.serial;
    }
    const key = diagnosticsAckKey(entry.source, serial, entry.code);
    if (map.has(key)) return diagnosticsAckSeparate();
    map.set(key, { source: entry.source, serial, code: entry.code,
      acked_us: diagnosticsDecimal(entry.acked_us) ? entry.acked_us : null });
  }
  return { available: true, map };
}

function diagnosticsAckErrorText(error) {
  const status = error && error.status;
  const base = status === 400 ? t("diagnostics_fault_ack_error_request")
    : status === 409 ? t("diagnostics_fault_ack_error_conflict")
      : status === 503 ? t("diagnostics_fault_ack_error_unavailable")
        : t("diagnostics_fault_ack_error");
  return base + (status ? " (HTTP " + status + ")" : "");
}

function leaveDiagnostics() {
  ++diagnosticsGeneration;
  diagnosticsDispose();
  diagnosticsDispose = () => {};
}

async function loadDiagnostics() {
  leaveDiagnostics();
  const restored = diagnosticsChecksContext && diagnosticsChecksContext.stage === "checks" &&
    diagnosticsChecksContext.url === location.pathname + location.search ? diagnosticsChecksContext : null;
  diagnosticsChecksContext = null;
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
  const current = () => !disposed && generation === diagnosticsGeneration && location.hash === "#diagnostics";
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
  const requestAck = async body => {
    if (!current() || document.hidden) throw new Error(t("status_unavailable"));
    const request = new AbortController();
    let deadline, rejectRead;
    const cancelled = new Promise((resolve, reject) => { rejectRead = reject; });
    const cancel = () => { request.abort(); rejectRead(new Error(t("status_unavailable"))); };
    requests.add(cancel);
    deadline = setTimeout(cancel, 3000);
    try {
      const response = await Promise.race([fetch(API + "/diagnostics/fault-acks/ack", {
        method: "POST", headers: { "Content-Type": "application/json" },
        body: JSON.stringify(body), signal: request.signal }), cancelled]);
      return await Promise.race([apiResult(response), cancelled]);
    } finally { clearTimeout(deadline); requests.delete(cancel); }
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
  if (restored && restored.zone) {
    const pending = document.createElement("option");
    pending.value = restored.zone; pending.textContent = t("watering_owner_zone") + " " + restored.zone;
    selection.appendChild(pending);
  }
  selection.value = restored ? restored.zone : "";
  const refresh = add(ownerPanel, "button", t("diagnostics_refresh"));
  refresh.type = "button";
  const detail = add(ownerPanel, "div", "");
  const checksLink = add(ownerPanel, "a", t("diagnostics_open_checks"));
  checksLink.setAttribute("href", "#system-checks");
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
  if (restored) lookupInput.value = restored.lookup;
  checksLink.addEventListener("click", event => {
    if (event.defaultPrevented || event.button !== 0 || event.metaKey || event.ctrlKey || event.shiftKey || event.altKey) return;
    diagnosticsChecksContext = { zone: selection.value, lookup: lookupInput.value,
      url: location.pathname + location.search, stage: "outbound" };
    diagnosticsChecksFocus = "system-checks";
  });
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
  let sensorSequence = 0, sensorController = null, sensorExpiry, sensorView = null;
  let topologySequence = 0, topologyController = null, topologyExpiry;
  const clearTopology = (render = true) => {
    ++topologySequence;
    if (topologyController) topologyController.abort();
    topologyController = null;
    clearTimeout(topologyExpiry);
    if (sensorView && sensorView.ack) sensorView.ack.state = diagnosticsAckSeparate();
    if (render && sensorView) {
      renderDiagnosticsTopology(sensorView, null);
      sensorView.topologyButton.disabled = document.hidden;
    }
  };
  const refreshTopology = async () => {
    if (!current() || document.hidden || !sensorView) return;
    clearTopology();
    const seq = topologySequence, controller = new AbortController(), started = performance.now();
    topologyController = controller;
    sensorView.topologyButton.disabled = true;
    const live = () => current() && !document.hidden && seq === topologySequence && !controller.signal.aborted;
    try {
      const body = await read("/network", controller.signal);
      const now = performance.now();
      if (!live() || !Number.isFinite(started) || !Number.isFinite(now) || now < started || now - started >= DIAGNOSTICS_TTL) return;
      renderDiagnosticsTopology(sensorView, body);
      topologyExpiry = setTimeout(() => { if (live()) clearTopology(); }, DIAGNOSTICS_TTL - (now - started));
      const ackSequence = diagnosticsAckSequence;
      try {
        const observed = diagnosticsFaultAcks(await read("/diagnostics/fault-acks", controller.signal));
        const observedAt = performance.now();
        if (live() && ackSequence === diagnosticsAckSequence && Number.isFinite(observedAt) &&
            observedAt >= started && observedAt - started < DIAGNOSTICS_TTL) {
          sensorView.ack.state = observed;
          sensorView.ack.redraw();
        }
      } catch (error) {
        if (live()) { sensorView.ack.state = diagnosticsAckSeparate(); sensorView.ack.redraw(); }
      }
      if (!live()) return;
    } catch (error) {
      if (live()) renderDiagnosticsTopology(sensorView, null);
    } finally {
      if (live()) { topologyController = null; sensorView.topologyButton.disabled = false; }
    }
  };
  const clearSensors = (render = true) => {
    ++sensorSequence;
    if (sensorController) sensorController.abort();
    sensorController = null;
    clearTimeout(sensorExpiry);
    if (render && sensorView) {
      renderDiagnosticsSensors(sensorView.list, null);
      sensorView.button.disabled = document.hidden;
    }
  };
  const refreshSensors = async () => {
    if (!current() || document.hidden || !sensorView) return;
    clearSensors();
    const seq = sensorSequence, controller = new AbortController(), started = performance.now();
    sensorController = controller;
    sensorView.button.disabled = true;
    const live = () => current() && !document.hidden && seq === sensorSequence && !controller.signal.aborted;
    try {
      const body = await read("/telemetry/devices", controller.signal);
      const now = performance.now();
      if (!live() || !Number.isFinite(started) || !Number.isFinite(now) || now < started || now - started >= DIAGNOSTICS_TTL) return;
      renderDiagnosticsSensors(sensorView.list, body);
      sensorExpiry = setTimeout(() => { if (live()) clearSensors(); }, DIAGNOSTICS_TTL - (now - started));
    } catch (error) {
      if (live()) renderDiagnosticsSensors(sensorView.list, null);
    } finally {
      if (live()) { sensorController = null; sensorView.button.disabled = false; }
    }
  };
  const sensorVisibility = () => {
    lookupVisibility();
    if (document.hidden) { clearSensors(); clearTopology(); }
    else if (current()) { refreshSensors(); refreshTopology(); }
  };
  document.addEventListener("visibilitychange", sensorVisibility);
  diagnosticsDispose = () => {
    clearLookup();
    clearSensors(false);
    clearTopology(false);
    disposed = true; ++sequence; clearTimeout(expiry); unsubscribe();
    requests.forEach(cancel => cancel());
    selection.removeEventListener("change", refreshOwner);
    refresh.removeEventListener("click", refreshOwner);
    lookupForm.removeEventListener("submit", lookupOperation);
    lookupInput.removeEventListener("input", clearLookup); lookupInput.removeEventListener("change", clearLookup);
    document.removeEventListener("visibilitychange", sensorVisibility);
  };
  update();
  const ownerRead = refreshOwner();
  const paths = ["/status", "/devices",
    "/history/logs?channel=event&limit=20"];
  const results = await Promise.allSettled(paths.map(path => read(path)));
  if (!current()) return;
  const data = {};
  ["status", "devices", "events"].forEach((key, index) => {
    if (key !== null) data[key] = results[index].status === "fulfilled" ? results[index].value : null;
  });
  sensorView = renderDiagnostics(legacyPanel, data, {
    current,
    inFlight: new Set(),
    errors: new Map(),
    state: diagnosticsAckSeparate(),
    post: requestAck,
    reconcile: refreshTopology,
  });
  sensorView.button.addEventListener("click", refreshSensors);
  sensorView.topologyButton.addEventListener("click", refreshTopology);
  if (!document.hidden) await Promise.all([refreshTopology(), refreshSensors()]);
  else { clearTopology(); clearSensors(); }
  await ownerRead;
}

function renderDiagnostics(el, data, ack) {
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

  // /devices has an online=true fallback without an explicit source-availability flag.
  const unavailable = document.createElement("p");
  unavailable.textContent = t("status_unavailable");
  health.appendChild(unavailable);
  el.appendChild(health);

  /* RS-485 network + link state. */
  const net = document.createElement("div");
  net.className = "panel";
  const topologyButton = document.createElement("button");
  topologyButton.type = "button";
  topologyButton.textContent = t("diagnostics_refresh");
  const topologyNotice = document.createElement("p");
  topologyNotice.textContent = t("diagnostics_topology_freshness");
  const topologyContent = document.createElement("div");
  net.appendChild(topologyButton);
  net.appendChild(topologyNotice);
  net.appendChild(topologyContent);
  el.appendChild(net);

  /* Active fault list (WC/PC/VC fault flags). */
  const faults = document.createElement("div");
  faults.className = "panel";
  el.appendChild(faults);
  const topologyView = { topologyContent, faults, topologyButton, ack };
  if (ack) ack.redraw = () => {
    ack.revision = (ack.revision || 0) + 1;
    topologyView.faults.innerHTML = "";
    renderFaultList(topologyView.faults, { network: topologyView.network }, ack);
  };
  renderDiagnosticsTopology(topologyView, data.network);

  /* Per-device sensor readings. */
  const sensors = document.createElement("div");
  sensors.className = "panel";
  const sensorsTitle = document.createElement("h3");
  sensorsTitle.textContent = t("diagnostics_sensors");
  sensors.appendChild(sensorsTitle);
  const sensorNotice = document.createElement("p");
  sensorNotice.textContent = t("diagnostics_sensors_freshness");
  sensors.appendChild(sensorNotice);
  const sensorButton = document.createElement("button");
  sensorButton.type = "button";
  sensorButton.textContent = t("diagnostics_sensors_refresh");
  sensors.appendChild(sensorButton);
  const sensorContent = document.createElement("div");
  sensors.appendChild(sensorContent);
  renderDiagnosticsSensors(sensorContent, data.telemetryDevices);
  el.appendChild(sensors);

  /* Retained event-channel scalars, not classified error or canonical events. */
  const logs = document.createElement("div");
  logs.className = "panel";
  const logsTitle = document.createElement("h3");
  logsTitle.textContent = t("log_title");
  logs.appendChild(logsTitle);
  el.appendChild(logs);
  if (data.events && Array.isArray(data.events.entries)) renderLogList(logs, data.events.entries, { nextCursor: null });
  else logs.appendChild(errorText(t("status_unavailable")));
  topologyView.list = sensorContent;
  topologyView.button = sensorButton;
  return topologyView;
}

function renderDiagnosticsTopology(view, network) {
  view.network = network;
  if (view.ack) view.ack.revision = (view.ack.revision || 0) + 1;
  view.topologyContent.innerHTML = "";
  view.faults.innerHTML = "";
  const entries = list => Array.isArray(list) && list.every(item => item && typeof item === "object" &&
    !Array.isArray(item) && typeof item.serial === "string" && !!item.serial.trim() && typeof item.online === "boolean");
  if (network && diagnosticsFaultsValid(network) && ["ok", "degraded", "fault"].includes(network.bus) &&
      entries(network.pcs) && entries(network.vcs)) {
    renderNetwork(view.topologyContent, network);
    // A recent HTTP receipt does not establish source observation freshness.
    if (view.topologyContent.querySelectorAll) {
      view.topologyContent.querySelectorAll(".status-online, .network-bus-ok").forEach(node => {
        node.classList.remove("status-online", "network-bus-ok");
      });
    }
  } else {
    const unavailable = document.createElement("p");
    unavailable.textContent = t("status_unavailable");
    view.topologyContent.appendChild(unavailable);
  }
  renderFaultList(view.faults, { network }, view.ack);
}

function renderDiagnosticsSensors(container, telemetryDevices) {
  container.innerHTML = "";
  const sensorList = document.createElement("ul");
  const devices = telemetryDevices && telemetryDevices.devices;
  for (const vc of Array.isArray(devices) ? devices : []) {
    const li = document.createElement("li");
    if (!vc || typeof vc !== "object" || Array.isArray(vc)) {
      li.textContent = t("status_unavailable");
      sensorList.appendChild(li);
      continue;
    }
    const reading = (flag, value, format, inRange = () => true) => vc.online === true && vc.valid &&
      typeof vc.valid === "object" && !Array.isArray(vc.valid) && vc.valid[flag] === true &&
      Number.isSafeInteger(value) && inRange(value) ? format(value) : t("status_unavailable");
    const parts = [
      typeof vc.serial === "string" && vc.serial.trim() ? vc.serial : t("status_unavailable"),
      typeof vc.online === "boolean" ? t(vc.online ? "status_online" : "status_offline") : t("status_unavailable"),
      t("sensor_light") + ": " + reading("light", vc.light_lux, value => value + " lx", value => value >= 0),
      t("sensor_temp") + ": " + reading("temp", vc.temp_mc, value => (value / 1000).toFixed(2) + " \u00b0C", value => value >= -273150),
      t("sensor_moisture") + ": " + reading("moisture", vc.moisture_pct, value => value + "%", value => value >= 0 && value <= 100),
    ];
    li.textContent = parts.join(" \u2014 ");
    sensorList.appendChild(li);
  }
  if (!Array.isArray(devices) || !devices.length) {
    const empty = document.createElement("li");
    empty.textContent = t(Array.isArray(devices) ? "diagnostics_sensors_empty" : "status_unavailable");
    sensorList.appendChild(empty);
  }
  container.appendChild(sensorList);
}

function renderFaultList(el, data, ack) {
  const title = document.createElement("h3");
  title.textContent = t("diagnostics_faults");
  el.appendChild(title);

  const faults = collectFaults(data);
  if (!faults.length) {
    const p = document.createElement("p");
    p.textContent = t(diagnosticsFaultsValid(data.network) ? "diagnostics_no_reported_faults" : "status_unavailable");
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
  const details = collectFaultDetails(data);
  renderFaultDetails(el, details, diagnosticsFaultsValid(data.network) ? ack : null);
  if (details.length && ack) {
    const note = document.createElement("p");
    note.textContent = t(ack.state.available ? "diagnostics_fault_ack_notice" : "diagnostics_fault_ack_unavailable");
    if (!ack.state.available) note.className = "status-warn";
    el.appendChild(note);
  }
  if (!diagnosticsFaultsValid(data.network)) {
    const unavailable = document.createElement("p");
    unavailable.textContent = t("status_unavailable");
    el.appendChild(unavailable);
  }
}

function renderFaultDetails(el, details, ack) {
  if (!details.length) return;
  const title = document.createElement("h4");
  title.textContent = t("diagnostics_fault_details");
  el.appendChild(title);
  const list = document.createElement("ul");
  for (const fault of details) {
    const li = document.createElement("li");
    li.className = fault.offline ? "status-warn" : "status-err";
    const parts = [
      t("diagnostics_fault_source") + ": " + fault.source,
      t("diagnostics_fault_kind") + ": " + t(fault.offline ? "diagnostics_fault_kind_offline" : "diagnostics_fault_kind_fault"),
    ];
    if (fault.code !== null) parts.push(t("diagnostics_fault_code") + ": " + fault.code);
    parts.push(t("diagnostics_fault_device") + ": " + (fault.identity === null
      ? t("diagnostics_fault_identity_unavailable") : fault.identity));
    li.textContent = parts.join(" \u2014 ");
    if (ack && !fault.offline && fault.code !== null) renderFaultAck(ack, fault, li);
    list.appendChild(li);
  }
  el.appendChild(list);
}

function renderFaultAck(ack, fault, li) {
  const source = fault.source.toLowerCase();
  const serial = fault.identity === null ? "" : fault.identity;
  const key = diagnosticsAckKey(source, serial, fault.code);
  const revision = ack.revision;
  const known = ack.state.available && ack.state.map.get(key);
  if (known) {
    const marker = document.createElement("span");
    marker.textContent = " \u2014 " + t("diagnostics_fault_ack_acknowledged") + " \u2014 " + (known.acked_us !== null
      ? t("diagnostics_fault_ack_time") + ": " + known.acked_us : t("diagnostics_fault_ack_time_unknown"));
    li.appendChild(marker);
  }
  if (ack.inFlight.has(key) || diagnosticsAckUncertain.has(key)) {
    const note = document.createElement("span");
    note.textContent = (known ? " \u2014 " : " ") + t(ack.inFlight.has(key) ? "diagnostics_fault_ack_pending" : "diagnostics_fault_ack_uncertain") +
      (ack.errors && ack.errors.has(key) ? " " + ack.errors.get(key) : "");
    li.appendChild(note);
    return;
  }
  if (!ack.state.available || known) return;
  if (source !== "wc" && fault.identity === null) return;
  const button = document.createElement("button");
  button.type = "button";
  button.disabled = ack.inFlight.has(key);
  button.textContent = t(button.disabled ? "diagnostics_fault_ack_pending" : "diagnostics_fault_ack_action");
  const note = document.createElement("span");
  note.className = "error";
  note.textContent = ack.errors && ack.errors.get(key) || "";
  button.addEventListener("click", async () => {
    if (!ack.current() || document.hidden || revision !== ack.revision || ack.inFlight.has(key) || ack.state.map.has(key)) return;
    ack.inFlight.add(key);
    diagnosticsAckUncertain.add(key);
    ++diagnosticsAckSequence;
    ack.state = diagnosticsAckSeparate();
    if (ack.errors) ack.errors.delete(key);
    button.disabled = true;
    button.textContent = t("diagnostics_fault_ack_pending");
    note.textContent = "";
    const body = { source, code: fault.code };
    if (source !== "wc") body.serial = serial;
    try {
      const result = await ack.post(body);
      if (!result || typeof result !== "object" || Array.isArray(result) || result.ok !== true) throw new Error("ambiguous acknowledgement response");
      diagnosticsAckUncertain.delete(key);
    } catch (error) {
      // Only a validated bad request is known not to reach the store.
      if (error && error.status === 400) diagnosticsAckUncertain.delete(key);
      if (ack.current() && ack.errors) ack.errors.set(key, diagnosticsAckErrorText(error));
    } finally {
      ack.inFlight.delete(key);
      ++diagnosticsAckSequence;
      if (ack.current() && !document.hidden) ack.reconcile();
    }
  });
  li.appendChild(button);
  li.appendChild(note);
}

function diagnosticsFaultDeviceValid(device) {
  return !!device && typeof device === "object" &&
    typeof device.online === "boolean" && Array.isArray(device.fault_flags) &&
    device.fault_flags.every(fault => typeof fault === "string") &&
    (device.serial === undefined || typeof device.serial === "string");
}

function diagnosticsFaultsValid(net) {
  return !!net && Array.isArray(net.wc_faults) && net.wc_faults.every(fault => typeof fault === "string") &&
    [net.pcs, net.vcs].every(devices => Array.isArray(devices) && devices.every(diagnosticsFaultDeviceValid)) &&
    Number.isSafeInteger(net.pc_count) && net.pc_count === net.pcs.length &&
    Number.isSafeInteger(net.vc_count) && net.vc_count === net.vcs.length;
}

function collectFaultDetails(data) {
  const out = [];
  const net = data.network || {};
  for (const code of Array.isArray(net.wc_faults) ? net.wc_faults : []) {
    if (typeof code === "string") out.push({ source: "WC", code, identity: null, offline: false });
  }
  for (const [source, devices] of [["PC", net.pcs], ["VC", net.vcs]]) {
    for (const device of Array.isArray(devices) ? devices : []) {
      if (!device || typeof device !== "object") continue;
      const identity = typeof device.serial === "string" && device.serial.length ? device.serial : null;
      if (device.online === false) out.push({ source, code: null, identity, offline: true });
      if (Array.isArray(device.fault_flags)) {
        for (const code of device.fault_flags) {
          if (typeof code === "string") out.push({ source, code, identity, offline: false });
        }
      }
    }
  }
  return out;
}

function diagnosticsDeviceLabel(source, device) {
  return typeof device.serial === "string" && device.serial.length ? source + " " + device.serial : source;
}

function collectFaults(data) {
  const out = [];
  const net = data.network || {};

  for (const fault of Array.isArray(net.wc_faults) ? net.wc_faults : []) {
    if (typeof fault === "string") {
      out.push(fault === "rs485" ? t("fault_wc_rs485") : "WC: " + fault);
    }
  }
  for (const pc of Array.isArray(net.pcs) ? net.pcs : []) {
    if (!pc || typeof pc !== "object") continue;
    if (pc.online === false) {
      out.push(diagnosticsDeviceLabel("PC", pc) + ": " + t("status_offline"));
    }
    if (Array.isArray(pc.fault_flags)) {
      for (const f of pc.fault_flags) {
        if (typeof f === "string") out.push(diagnosticsDeviceLabel("PC", pc) + ": " + t("fault_pc_" + f));
      }
    }
  }
  for (const vc of Array.isArray(net.vcs) ? net.vcs : []) {
    if (!vc || typeof vc !== "object") continue;
    if (vc.online === false) {
      out.push(diagnosticsDeviceLabel("VC", vc) + ": " + t("status_offline"));
    }
    if (Array.isArray(vc.fault_flags)) {
      for (const f of vc.fault_flags) {
        if (typeof f === "string") out.push(diagnosticsDeviceLabel("VC", vc) + ": " + t("fault_vc_" + f));
      }
    }
  }
  return out;
}
