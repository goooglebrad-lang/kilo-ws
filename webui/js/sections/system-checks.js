/* Read-only Status foundation and gated self-test scenarios. */

let systemChecksLoad = 0;
let systemChecksRead = null;
let systemChecksUncertain = false;
let systemChecksExpiry = null;
let systemChecksAbortListener = null;
let systemChecksVisibilityListener = null;
let systemChecksReportExpiry = null;
const SYSTEM_CHECKS_TTL = 6000;
const SYSTEM_CHECKS_DEADLINE = 3000;
const systemChecksCurrent = generation => generation === systemChecksLoad && location.hash === "#system-checks";
const systemChecksUint = value => Number.isInteger(value) && value >= 0 && value <= 0xffffffff;
const systemChecksQualified = value => systemChecksReportValid(value) && systemChecksUint(value.run_id) &&
  ["idle", "running", "completed", "incomplete", "cancelled"].includes(value.status) &&
  value.planned.length <= 32 && value.planned.every(systemChecksUint) &&
  value.results.length <= 32 && value.results.every(result => result && typeof result === "object" &&
    !Array.isArray(result) && systemChecksUint(result.id) &&
    ["pass", "skipped", "supported"].every(key => typeof result[key] === "boolean") &&
    ["poll_cycle_us", "lease_us", "utilization_permille"].every(key => result[key] === undefined || systemChecksUint(result[key])));
const systemChecksRunning = value => systemChecksQualified(value) && value.status === "running" && value.run_id > 0;
const systemChecksReportValid = value => value && typeof value === "object" && typeof value.status === "string" &&
  Array.isArray(value.planned) && Array.isArray(value.results);

async function systemChecksRequest(parent, path, body) {
  const request = new AbortController();
  let rejectCancel;
  const cancelled = new Promise((resolve, reject) => { rejectCancel = reject; });
  const cancel = () => { request.abort(); rejectCancel(new Error(t("check_request_timeout"))); };
  if (parent.signal.aborted) { cancel(); return cancelled; }
  parent.signal.addEventListener("abort", cancel, { once: true });
  const startedAt = performance.now();
  const deadline = setTimeout(cancel, SYSTEM_CHECKS_DEADLINE);
  try {
    const result = await Promise.race([body === undefined ? getJson(path, { signal: request.signal }) :
      postJson(path, body, { signal: request.signal }), cancelled]);
    const elapsed = performance.now() - startedAt;
    if (!Number.isFinite(elapsed) || elapsed < 0 || elapsed >= SYSTEM_CHECKS_DEADLINE) {
      request.abort();
      throw new Error(t("check_request_timeout"));
    }
    return result;
  } finally {
    clearTimeout(deadline);
    parent.signal.removeEventListener("abort", cancel);
  }
}

function leaveSystemChecks() {
  ++systemChecksLoad;
  if (systemChecksAbortListener) safetyAbort.listeners.delete(systemChecksAbortListener);
  systemChecksAbortListener = null;
  if (systemChecksVisibilityListener) document.removeEventListener("visibilitychange", systemChecksVisibilityListener);
  systemChecksVisibilityListener = null;
  if (systemChecksRead) systemChecksRead.abort();
  clearTimeout(systemChecksExpiry); systemChecksExpiry = null;
  clearTimeout(systemChecksReportExpiry); systemChecksReportExpiry = null;
  systemChecksRead = null;
}

/* Self-test stage -> check-id mapping (system.md §5): the backend records each
 * check id independently, so the UI maps a scenario preset to a check list and
 * renders the result matrix back by id. */
const checkPresets = {
  minimal: [1, 2],           /* WC electronics/power + config (WC only) */
  medium: [1, 2, 3, 4, 5],   /* WC + PC + VC electronics + sensors */
  maximum: [1, 2, 3, 4, 5, 6, 7], /* + RS-485 load test + hydraulics */
};

const checkStageNames = {
  1: "check_stage_electronics_power",
  2: "check_stage_config",
  3: "check_stage_pc",
  4: "check_stage_vc",
  5: "check_stage_sensors",
  6: "check_stage_comm",
  7: "check_stage_hydraulics",
};

const checkFormat = (key, values) => t(key).replace(/\{(\w+)\}/g,
  (_, name) => String(values[name] ?? ""));

async function loadSystemChecks() {
  leaveSystemChecks();
  const generation = systemChecksLoad;
  const controller = new AbortController();
  systemChecksRead = controller;
  let visibilityGeneration = 0, onHidden = null;
  systemChecksVisibilityListener = () => {
    if (document.hidden) { ++visibilityGeneration; if (onHidden) onHidden(); }
  };
  document.addEventListener("visibilitychange", systemChecksVisibilityListener);
  const el = document.getElementById("system-checks-content");
  el.innerHTML = "";
  const back = document.createElement("a");
  const setupOrigin = typeof setupChecksContext !== "undefined" && setupChecksContext && setupChecksContext.stage === "checks";
  back.textContent = t(setupOrigin ? "checks_return_setup" : "checks_return_diagnostics");
  back.setAttribute("href", setupOrigin ? "#configuration" : "#diagnostics");
  back.addEventListener("click", event => {
    if (!event.defaultPrevented && event.button === 0 && !event.metaKey && !event.ctrlKey && !event.shiftKey && !event.altKey)
      diagnosticsChecksFocus = setupOrigin ? null : "diagnostics";
  });
  el.appendChild(back);
  const uncertainty = document.createElement("p");
  uncertainty.setAttribute("role", "status");
  el.appendChild(uncertainty);
  const showUncertainty = () => { uncertainty.textContent = systemChecksUncertain ? t("check_action_uncertain") : ""; };
  showUncertainty();
  const limitation = document.createElement("p");
  limitation.textContent = t("check_uncertainty_limit");
  el.appendChild(limitation);
  const summary = document.createElement("div");
  const checks = document.createElement("div");
  el.appendChild(summary); el.appendChild(checks);
  renderSystemStatus(summary, null);
  const loadChecks = async () => {
    try {
      const acquiredAt = performance.now();
      const visibleAtRequest = !document.hidden;
      const requestVisibility = visibilityGeneration;
      const checkrun = await systemChecksRequest(controller, "/check-runs");
      if (!systemChecksCurrent(generation)) return;
      if (!systemChecksQualified(checkrun)) throw new Error(t("status_unavailable"));
      let owner = null, ownerError = null;
      try { owner = await systemChecksRequest(controller, "/config/owner"); }
      catch (e) { ownerError = e; }
      if (!systemChecksCurrent(generation)) return;
      setState({ checkrun: checkrun });
      renderSystemChecks(checks, checkrun, owner, ownerError, generation, controller,
        visibleAtRequest && !document.hidden && requestVisibility === visibilityGeneration ? acquiredAt : null,
        showUncertainty, () => visibilityGeneration, handler => { onHidden = handler; });
    } catch (e) {
      if (!systemChecksCurrent(generation)) return;
      checks.innerHTML = "";
      checks.appendChild(errorText(e));
      const retry = document.createElement("button");
      retry.type = "button"; retry.textContent = t("check_retry");
      retry.addEventListener("click", async () => {
        if (!systemChecksCurrent(generation) || retry.disabled) return;
        retry.disabled = true;
        await loadChecks();
      });
      checks.appendChild(retry);
    }
  };
  // Independent reads: missing checks must not hide inventory, or vice versa.
  await Promise.all([
    (async () => {
      let devices = null;
      try { devices = await systemChecksRequest(controller, "/devices"); } catch (e) { /* Unavailable, not empty. */ }
      if (systemChecksCurrent(generation)) renderSystemStatus(summary, devices);
    })(),
    loadChecks(),
  ]);
}

function renderSystemStatus(el, inventory) {
  el.innerHTML = "";
  const add = (parent, tag, text) => {
    const node = document.createElement(tag);
    node.textContent = text;
    parent.appendChild(node);
    return node;
  };
  const indices = add(el, "div", "");
  indices.setAttribute("aria-label", t("check_status_indices"));
  // Legacy /telemetry/current contains seeded uptime/battery values and lacks
  // qualified source/boot/model evidence. Do not promote it to physical indices.
  for (const [label, reason] of [
    ["check_on_time", "check_on_time_unavailable"],
    ["check_water_tank", "check_water_tank_unavailable"],
    ["check_power", "check_power_unavailable"],
  ]) {
    const card = add(indices, "div", "");
    card.className = "config-card";
    add(card, "h3", t(label));
    add(card, "p", t("status_unavailable"));
    add(card, "p", t(reason));
  }
  const components = add(el, "div", "");
  components.className = "config-card";
  add(components, "h3", t("check_system_components"));
  add(components, "p", t("check_inventory_notice"));
  // Only the source-backed branch of /devices emits found + serials. The
  // fallback lists synthetic online devices and must never become inventory.
  const valid = inventory && inventory.found && Array.isArray(inventory.devices) &&
    ["pc", "vc"].every(role => Number.isSafeInteger(inventory.found[role]) && inventory.found[role] >= 0 &&
      inventory.devices.filter(device => device && device.id === role).length === inventory.found[role]) &&
    inventory.devices.every(device => device && ["pc", "vc"].includes(device.id) &&
      typeof device.serial === "string" && device.serial.trim().length > 0 && typeof device.online === "boolean") &&
    new Set(inventory.devices.map(device => device.id + ":" + device.serial)).size === inventory.devices.length;
  for (const role of ["pc", "wc", "vc"]) {
    add(components, "h4", role.toUpperCase());
    if (role === "wc") {
      add(components, "p", t("check_identity_unavailable"));
    } else if (!valid) {
      add(components, "p", t("check_inventory_unavailable"));
    } else {
      const devices = inventory.devices.filter(device => device.id === role);
      if (!devices.length) add(components, "p", checkFormat("check_none_reported", { role: role.toUpperCase() }));
      for (const device of devices) {
        add(components, "p", checkFormat("check_device_line",
          { role: role.toUpperCase(), serial: device.serial }));
      }
    }
  }
  const debug = add(components, "a", t("check_debug_evidence"));
  debug.setAttribute("href", "#diagnostics");
}

function renderSystemChecks(el, checkrun, owner, ownerError, generation, controller, reportObservedAt,
  showUncertainty, visibilityGeneration, setHiddenHandler) {
  el.innerHTML = "";

  const card = document.createElement("div");
  card.className = "config-card";

  const title = document.createElement("h3");
  title.textContent = t("system_checks_title");
  card.appendChild(title);

  const presetRow = document.createElement("div");
  presetRow.className = "debug-actions";
  let draft = null, reviewed = false, busy = false;
  const legacy = value => value && value.attached === false && value.available === false && value.durable === false;
  let allowed = !!legacy(owner);
  const presetButtons = [];
  for (const name of ["minimal", "medium", "maximum"]) {
    const btn = document.createElement("button");
    btn.type = "button";
    btn.textContent = t("check_preset_" + name);
    btn.addEventListener("click", () => {
      if (busy) return;
      draft = name; reviewed = false; consent.checked = false;
      notice.innerHTML = "";
      scope.textContent = t("check_preset_" + name) + ": " + checkPresets[name].map(stageLabel).join(", ");
      for (const button of presetButtons) button.setAttribute("aria-pressed", String(button === btn));
      updateReview(); update();
    });
    btn.setAttribute("aria-pressed", "false");
    presetButtons.push(btn);
    presetRow.appendChild(btn);
  }
  card.appendChild(presetRow);

  const scope = document.createElement("p");
  scope.textContent = t("check_scope");
  card.appendChild(scope);
  const hydraulicWarning = document.createElement("p");
  hydraulicWarning.textContent = t("check_hydraulic_warning");
  card.appendChild(hydraulicWarning);
  const consentLabel = document.createElement("label");
  const consent = document.createElement("input");
  consent.type = "checkbox"; consent.checked = false;
  consentLabel.appendChild(consent);
  consentLabel.appendChild(document.createTextNode(" " + t("check_consent")));
  card.appendChild(consentLabel);
  const reviewBtn = document.createElement("button");
  reviewBtn.type = "button"; reviewBtn.textContent = t("check_review_selected");
  card.appendChild(reviewBtn);
  const startBtn = document.createElement("button");
  startBtn.type = "button"; startBtn.textContent = t("check_run_reviewed");
  card.appendChild(startBtn);
  const gate = document.createElement("p");
  gate.textContent = allowed ? t("check_gate_open") : t("check_gate_unavailable");
  card.appendChild(gate);
  const gateError = document.createElement("div");
  if (ownerError) gateError.appendChild(errorText(ownerError));
  card.appendChild(gateError);
  const retryOwner = document.createElement("button");
  retryOwner.type = "button"; retryOwner.textContent = t("check_owner_retry");
  card.appendChild(retryOwner);
  const reviewNotice = document.createElement("p");
  card.appendChild(reviewNotice);
  const notice = document.createElement("div");
  notice.setAttribute("role", "status");
  card.appendChild(notice);
  let cancelObservedAt = systemChecksRunning(checkrun) ? reportObservedAt : null;
  const refresh = document.createElement("button");
  refresh.type = "button"; refresh.textContent = t("check_refresh");
  card.appendChild(refresh);
  const freshness = document.createElement("p");
  freshness.textContent = t("check_refresh_notice");
  card.appendChild(freshness);
  const stale = document.createElement("p");
  stale.setAttribute("role", "status");
  card.appendChild(stale);
  const reportFresh = () => {
    const age = performance.now() - reportObservedAt;
    return systemChecksCurrent(generation) && !controller.signal.aborted && !document.hidden &&
      reportObservedAt !== null && systemChecksQualified(checkrun) && Number.isFinite(age) && age >= 0 && age < SYSTEM_CHECKS_TTL;
  };
  const update = () => {
    const fresh = reportFresh();
    if (!fresh && reviewed) { reviewed = false; consent.checked = false; updateReview(); }
    stale.textContent = fresh ? "" : t("check_report_stale");
    const hydraulic = draft === "maximum";
    consent.disabled = busy || !hydraulic;
    reviewBtn.disabled = !!(busy || safetyAbort.pending || !fresh || !draft || (hydraulic && !consent.checked));
    // The current API has no safe hydraulic contract. Never infer one from consent.
    startBtn.disabled = !!(busy || safetyAbort.pending || !fresh || !reviewed || !allowed || hydraulic ||
      (systemChecksQualified(checkrun) && checkrun.status === "running"));
    cancelBtn.disabled = busy || !cancelFresh();
    refresh.disabled = busy;
    retryOwner.disabled = busy;
    presetButtons.forEach(button => { button.disabled = busy; });
  };
  const cancelFresh = () => {
    const age = performance.now() - cancelObservedAt;
    return systemChecksCurrent(generation) && !controller.signal.aborted && !document.hidden &&
      cancelObservedAt !== null && systemChecksRunning(checkrun) && Number.isFinite(age) && age >= 0 && age < SYSTEM_CHECKS_TTL;
  };
  const expireCancel = () => {
    clearTimeout(systemChecksExpiry);
    if (cancelFresh()) systemChecksExpiry = setTimeout(() => {
      if (!systemChecksCurrent(generation)) return;
      if (cancelFresh()) expireCancel(); else update();
    }, Math.max(1, Math.ceil(SYSTEM_CHECKS_TTL - (performance.now() - cancelObservedAt))));
  };
  const expireReport = () => {
    clearTimeout(systemChecksReportExpiry);
    if (reportFresh()) systemChecksReportExpiry = setTimeout(() => {
      if (!systemChecksCurrent(generation)) return;
      if (reportFresh()) expireReport(); else update();
    }, Math.max(1, Math.ceil(SYSTEM_CHECKS_TTL - (performance.now() - reportObservedAt))));
  };
  const updateReview = () => {
    reviewNotice.textContent = reviewed ? t("check_reviewed_scope") + ": " + checkPresets[draft].map(stageLabel).join(", ") + ". " +
      (draft === "maximum" ? t("check_hydraulic_unavailable_suffix") : !allowed ?
        t("check_execution_unavailable_suffix") : t("check_confirm_once_suffix")) : "";
  };
  retryOwner.addEventListener("click", async () => {
    if (!systemChecksCurrent(generation) || busy) return;
    busy = true; allowed = false; gate.textContent = t("check_gate_unavailable");
    gateError.innerHTML = ""; updateReview(); update();
    try {
      const observed = await systemChecksRequest(controller, "/config/owner");
      if (!systemChecksCurrent(generation)) return;
      allowed = !!legacy(observed);
      gate.textContent = allowed ? t("check_gate_open") : t("check_gate_unavailable");
      updateReview();
    } catch (e) {
      if (systemChecksCurrent(generation)) gateError.appendChild(errorText(e));
    } finally { if (systemChecksCurrent(generation)) { busy = false; update(); } }
  });
  consent.addEventListener("change", () => { reviewed = false; updateReview(); update(); });
  reviewBtn.addEventListener("click", () => {
    if (busy || safetyAbort.pending || !reportFresh() || !draft || (draft === "maximum" && !consent.checked)) return;
    reviewed = true;
    updateReview();
    update();
  });
  startBtn.addEventListener("click", async () => {
    if (!systemChecksCurrent(generation) || busy || safetyAbort.pending || !reportFresh() || !reviewed || !allowed || !draft ||
        draft === "maximum" || (systemChecksQualified(checkrun) && checkrun.status === "running")) return;
    const abortGeneration = safetyAbort.generation;
    const ids = checkPresets[draft].slice();
    const previousUncertainty = systemChecksUncertain;
    let dispatched = false;
    busy = true; reviewed = false; consent.checked = false; notice.innerHTML = ""; updateReview(); update();
    try {
      const currentOwner = await systemChecksRequest(controller, "/config/owner");
      if (!systemChecksCurrent(generation)) return;
      if (!legacy(currentOwner)) throw new Error(t("check_service_unavailable"));
      if (safetyAbort.pending || abortGeneration !== safetyAbort.generation || !reportFresh() ||
          (systemChecksQualified(checkrun) && checkrun.status === "running")) return;
      cancelObservedAt = null;
      reportObservedAt = null;
      systemChecksUncertain = true; dispatched = true; showUncertainty(); update();
      const result = await systemChecksRequest(controller, "/check-runs", { checks: ids });
      if (!systemChecksCurrent(generation)) return;
      if (!result || result.status !== "running" || !Number.isSafeInteger(result.run_id) || result.run_id <= 0)
        throw new Error(t("check_unexpected_ack"));
      systemChecksUncertain = previousUncertainty;
      showUncertainty();
      await loadSystemChecks();
    } catch (e) {
      if (!systemChecksCurrent(generation)) return;
      if (!dispatched) {
        allowed = false;
        gate.textContent = t("check_gate_unavailable");
      }
      notice.appendChild(errorText(e));
      if (dispatched) {
        const warning = document.createElement("p");
        warning.textContent = t("check_run_unconfirmed");
        notice.appendChild(warning);
      }
    } finally { if (systemChecksCurrent(generation)) { busy = false; update(); } }
  });

  const cancelBtn = document.createElement("button");
  cancelBtn.type = "button";
  cancelBtn.textContent = t("diagnostics_cancel");
  cancelBtn.addEventListener("click", async () => {
    if (!systemChecksCurrent(generation) || busy || !cancelFresh()) return;
    const previousUncertainty = systemChecksUncertain;
    busy = true; reviewed = false; consent.checked = false; notice.innerHTML = ""; updateReview(); update();
    try {
      cancelObservedAt = null;
      reportObservedAt = null;
      systemChecksUncertain = true; showUncertainty(); update();
      const result = await systemChecksRequest(controller, "/check-runs/cancel", {});
      if (!systemChecksCurrent(generation)) return;
      if (!result || result.status !== "cancelled") throw new Error(t("check_unexpected_ack"));
      systemChecksUncertain = previousUncertainty;
      showUncertainty();
      await loadSystemChecks();
    } catch (e) { if (systemChecksCurrent(generation)) notice.appendChild(errorText(e)); }
    finally { if (systemChecksCurrent(generation)) { busy = false; update(); } }
  });
  card.appendChild(cancelBtn);

  refresh.addEventListener("click", async () => {
    if (!systemChecksCurrent(generation) || busy) return;
    cancelObservedAt = null;
    reportObservedAt = null;
    clearTimeout(systemChecksExpiry);
    clearTimeout(systemChecksReportExpiry);
    busy = true; notice.innerHTML = ""; update();
    try {
      const startedAt = performance.now();
      const visibleAtRequest = !document.hidden;
      const requestVisibility = visibilityGeneration();
      const result = await systemChecksRequest(controller, "/check-runs");
      if (!systemChecksCurrent(generation)) return;
      if (!systemChecksQualified(result)) throw new Error(t("status_unavailable"));
      checkrun = result; setState({ checkrun }); renderCheckReport(report, checkrun);
      reportObservedAt = visibleAtRequest && !document.hidden && requestVisibility === visibilityGeneration() ? startedAt : null;
      cancelObservedAt = systemChecksRunning(result) ? reportObservedAt : null;
      expireCancel();
      expireReport();
    } catch (e) { if (systemChecksCurrent(generation)) notice.appendChild(errorText(e)); }
    finally { if (systemChecksCurrent(generation)) { busy = false; update(); } }
  });

  const report = document.createElement("div");
  report.className = "check-report";
  card.appendChild(report);

  el.appendChild(card);
  renderCheckReport(report, checkrun);
  let observedAbort = safetyAbort.generation;
  systemChecksAbortListener = () => {
    if (observedAbort !== safetyAbort.generation) {
      observedAbort = safetyAbort.generation;
      reviewed = false; consent.checked = false; updateReview();
    }
    update();
  };
  safetyAbort.listeners.add(systemChecksAbortListener);
  setHiddenHandler(() => {
    reportObservedAt = null; cancelObservedAt = null;
    clearTimeout(systemChecksReportExpiry); clearTimeout(systemChecksExpiry); update();
  });
  expireCancel();
  expireReport();
  update();
}

function renderCheckReport(el, checkrun) {
  el.innerHTML = "";
  if (!checkrun) {
    const p = document.createElement("p");
    p.textContent = t("status_unavailable");
    el.appendChild(p);
    return;
  }

  const dl = document.createElement("dl");
  dl.className = "debug-dl";
  appendCheck(dl, t("diagnostics_status"), checkrun.status);
  appendCheck(dl, "run_id", checkrun.run_id);
  appendCheck(dl, t("diagnostics_planned"),
    (checkrun.planned || []).map((n) => String(n)).join(", "));

  const results = (checkrun.results || []).map((r) => {
    /* Skipped and unsupported are not failures: never render them as FAIL. */
    const outcome = checkOutcome(r);
    const evidence = checkEvidence(r);
    return checkLabel(r) + ": " + outcome +
      (evidence.length ? " | " + evidence.join(" ") : "");
  });
  appendCheck(dl, t("diagnostics_results"), results.join("; ") || "\u2014");
  el.appendChild(dl);
}

/* Typed outcome evidence is fail-closed: only an explicitly recognized outcome
 * or the existing boolean verdict can produce PASS/FAIL. */
const checkOutcomeNames = new Set(["PASS", "FAIL", "SKIPPED", "UNSUPPORTED", "UNKNOWN"]);

function checkOutcome(r) {
  if (!r || typeof r !== "object") return "UNKNOWN";
  if (r.supported === false) return "UNSUPPORTED";
  if (r.skipped === true) return "SKIPPED";
  if (r.outcome !== undefined) {
    const typed = typeof r.outcome === "string" ? r.outcome.trim().toUpperCase() : "";
    if (!checkOutcomeNames.has(typed)) return "UNKNOWN";
    /* A typed verdict that contradicts the boolean verdict is not evidence. */
    if (typeof r.pass === "boolean" && (typed === "PASS" || typed === "FAIL")
        && (typed === "PASS") !== r.pass) return "UNKNOWN";
    return typed;
  }
  if (r.pass === true) return "PASS";
  if (r.pass === false) return "FAIL";
  return "UNKNOWN";
}

function checkLabel(r) {
  if (!r || typeof r !== "object") return stageLabel(undefined);
  const id = r.id;
  const name = checkText(r.name);
  if (name) return name + (id === undefined || id === null ? "" : " (" + t("check_evidence_id") + " " + String(id) + ")");
  return stageLabel(id);
}

function checkText(value) {
  return typeof value === "string" && value.trim().length > 0 ? value.trim() : null;
}

function checkScalar(value) {
  const text = checkText(value);
  if (text !== null) return text;
  if (typeof value === "number") return Number.isFinite(value) ? String(value) : null;
  if (typeof value === "bigint") return String(value);
  return null;
}

function checkTimestamp(value) {
  if (typeof value === "number") return Number.isFinite(value) && value >= 0 ? String(value) : null;
  if (typeof value === "bigint") return value >= 0n ? String(value) : null;
  const text = checkText(value);
  if (!text) return null;
  if (/^(0|[1-9][0-9]*)$/.test(text)) return text;
  const parsed = Date.parse(text);
  return Number.isFinite(parsed) && parsed >= 0 ? text : null;
}

function checkAgeValue(value) {
  if (typeof value === "number") return Number.isFinite(value) && value >= 0 ? String(value) : null;
  if (typeof value === "bigint") return value >= 0n ? String(value) : null;
  const text = checkText(value);
  return text && /^(0|[1-9][0-9]*)$/.test(text) ? text : null;
}

function optionalUnit(key) {
  return key.endsWith("_us") ? " us" : key.endsWith("_ms") ? " ms" : "";
}

function timeEvidence(r, keys, label) {
  const key = keys.find((candidate) => Object.prototype.hasOwnProperty.call(r, candidate));
  if (key === undefined) return t(label) + "=" + t("status_unknown");
  const value = checkTimestamp(r[key]);
  /* Only integer unit timestamps get a suffix; ISO/date text stays verbatim. */
  const unit = value !== null && /^[0-9]+$/.test(value) ? optionalUnit(key) : "";
  return t(label) + "=" + (value === null ? t("status_unknown") : value + unit);
}

function reasonCode(r) {
  for (const key of ["reason_code", "code", "reason"]) {
    const value = checkScalar(r[key]);
    if (value !== null) return value;
  }
  return null;
}

function checkBounded(r) {
  if (r.supported === false) return false;
  for (const value of [r.poll_cycle_us, r.lease_us, r.utilization_permille]) {
    if (typeof value === "number" && Number.isFinite(value) && value >= 0) return true;
  }
  return false;
}

function checkEvidence(r) {
  if (!r || typeof r !== "object") return [
    t("check_evidence_observed") + "=" + t("status_unknown"),
    t("check_evidence_age") + "=" + t("status_unavailable"),
  ];
  const evidence = [];
  if (r.id !== undefined && r.id !== null) evidence.push(t("check_evidence_id") + "=" + String(r.id));
  for (const [key, label] of [["source", "check_evidence_source"], ["severity", "check_evidence_severity"]]) {
    const value = checkScalar(r[key]);
    if (value !== null) evidence.push(t(label) + "=" + value);
  }
  const reason = reasonCode(r);
  if (reason !== null) evidence.push(t("check_evidence_reason") + "=" + reason);
  evidence.push(timeEvidence(r, ["observed_at_us", "observed_at_ms", "observed_at"], "check_evidence_observed"));
  if (["updated_at_us", "updated_at_ms", "updated_at"].some((candidate) =>
    Object.prototype.hasOwnProperty.call(r, candidate))) {
    evidence.push(timeEvidence(r, ["updated_at_us", "updated_at_ms", "updated_at"], "check_evidence_updated"));
  }
  const ageKey = ["age_us", "age_ms", "age"].find((candidate) =>
    Object.prototype.hasOwnProperty.call(r, candidate));
  if (ageKey === undefined) {
    evidence.push(t("check_evidence_age") + "=" + t("status_unavailable"));
  } else {
    const age = checkAgeValue(r[ageKey]);
    evidence.push(t("check_evidence_age") + "=" +
      (age === null ? t("status_unknown") : age + optionalUnit(ageKey)));
  }
  if (checkBounded(r)) evidence.push(t("check_evidence_bounded"));
  return evidence;
}

function stageLabel(id) {
  const key = checkStageNames[id];
  return key ? t(key) : "id " + id;
}

function appendCheck(dl, key, value) {
  const dt = document.createElement("dt");
  dt.textContent = key;
  const dd = document.createElement("dd");
  dd.textContent = value == null ? "\u2014" : String(value);
  dl.appendChild(dt);
  dl.appendChild(dd);
}
