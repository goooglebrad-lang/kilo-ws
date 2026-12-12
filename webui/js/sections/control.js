/* Control section: mode radios, pump toggle, per-valve open/close, run state. */

let controlLoad = 0;
let stopControlLive = () => {};
const controlIntentListeners = new Set();

const controlFormat = (key, values) => t(key).replace(/\{(\w+)\}/g,
  (_, name) => String(values[name] ?? ""));

function leaveControl() {
  ++controlLoad;
  stopControlLive();
  stopControlLive = () => {};
}

/* Read-only canonical IRG projection. These helpers only classify supplied
 * facts; they never compute a replacement dose or dispatch an operation. */
function irgU64(value) {
  return typeof value === "string" && /^(0|[1-9][0-9]{0,19})$/.test(value) &&
    BigInt(value) <= 18446744073709551615n;
}
function irgI64(value) {
  return typeof value === "string" && /^(0|[1-9][0-9]{0,18})$/.test(value) &&
    BigInt(value) <= 9223372036854775807n;
}
function irgOwn(zone, key) {
  return Object.prototype.hasOwnProperty.call(zone, key);
}
function irgOutletMask(zone) {
  if (!irgOwn(zone, "outlet_mask") || zone.outlet_mask == null) return null;
  const raw = typeof zone.outlet_mask === "string" && /^[0-9]{1,2}$/.test(zone.outlet_mask)
    ? Number(zone.outlet_mask) : zone.outlet_mask;
  return Number.isInteger(raw) && raw > 0 && raw <= 15 ? raw : undefined;
}
function irgMaskBits(mask) {
  let bits = 0;
  for (let value = mask; value; value >>= 1) bits += value & 1;
  return bits;
}
function irgOutlets(zone) {
  const mask = irgOutletMask(zone);
  return mask ? [0, 1, 2, 3].filter(outlet => (mask & (1 << outlet)) !== 0) : [zone.outlet];
}
function irgLineKey(zone) {
  return zone.pc_serial + ":" + zone.outlet;
}
/* One target card per stable ID or shared line; duplicate lines never fan out. */
function irgTargetGroups(zones) {
  const parent = zones.map((_, index) => index);
  const find = index => {
    while (parent[index] !== index) {
      parent[index] = parent[parent[index]];
      index = parent[index];
    }
    return index;
  };
  const union = (a, b) => {
    a = find(a); b = find(b);
    if (a !== b) parent[b] = a;
  };
  const byId = new Map(), byLine = new Map();
  zones.forEach((zone, index) => {
    if (byId.has(zone.id)) union(index, byId.get(zone.id));
    else byId.set(zone.id, index);
    const line = irgLineKey(zone);
    if (byLine.has(line)) union(index, byLine.get(line));
    else byLine.set(line, index);
  });
  const groups = new Map();
  zones.forEach((zone, index) => {
    const root = find(index);
    if (!groups.has(root)) groups.set(root, []);
    groups.get(root).push(zone);
  });
  return [...groups.values()];
}
function irgProjection(group) {
  const zone = group[0];
  const uniqueIds = [...new Set(group.map(item => item.id))];
  const lineKeys = new Set(group.map(irgLineKey));
  const masks = group.map(irgOutletMask);
  const invalidMask = masks.some(mask => mask === undefined);
  const multiOutlet = masks.some(mask => mask !== null && mask !== undefined && irgMaskBits(mask) > 1);
  const conflictingIds = group.length > 1 && uniqueIds.length > 1;
  const grouped = lineKeys.size > 1 || multiOutlet || conflictingIds;
  if (invalidMask) return { state: "unavailable", reason: "control_irg_reason_projection_malformed", grouped: false, uniqueIds };
  if (grouped) return { state: "unsupported", reason: "control_irg_reason_grouped", grouped: true, uniqueIds };
  if (zone.plant_count === 0) return { state: "ineligible", reason: "control_irg_reason_no_flowers", grouped: false, uniqueIds };
  const hasManual = ["manual_dose_ul", "manual_basis", "manual_max_runtime_us"].some(key => irgOwn(zone, key));
  if (!hasManual) return { state: "unavailable", reason: "control_irg_reason_projection_unsupported", grouped: false, uniqueIds };
  /* An absent or malformed enable flag is not evidence of an enabled target. */
  const enabledValid = irgOwn(zone, "enabled") && [0, 1].includes(zone.enabled);
  if (!irgU64(zone.manual_dose_ul) || !Number.isInteger(zone.manual_basis) ||
      ![0, 1].includes(zone.manual_basis) || !irgI64(zone.manual_max_runtime_us) ||
      !irgU64(zone.volume_limit_ul) || !enabledValid) {
    return { state: "unavailable", reason: "control_irg_reason_projection_malformed", grouped: false, uniqueIds };
  }
  if (zone.manual_dose_ul === "0") return { state: "ineligible", reason: "control_irg_reason_no_dose", grouped: false, uniqueIds };
  if (zone.manual_max_runtime_us === "0") return { state: "ineligible", reason: "control_irg_reason_no_runtime", grouped: false, uniqueIds };
  if (zone.volume_limit_ul === "0") return { state: "ineligible", reason: "control_irg_reason_no_volume", grouped: false, uniqueIds };
  if (zone.enabled === 0) {
    return { state: "ineligible", reason: "control_irg_reason_disabled", grouped: false, uniqueIds };
  }
  return { state: "eligible", reason: null, grouped: false, uniqueIds,
    dose: zone.manual_dose_ul, basis: zone.manual_basis, runtime: zone.manual_max_runtime_us,
    ceiling: zone.volume_limit_ul, enabled: 1 };
}
function irgIdempotencyKey() {
  const bytes = new Uint8Array(16);
  if (typeof crypto !== "undefined" && crypto && typeof crypto.getRandomValues === "function") {
    crypto.getRandomValues(bytes);
  } else {
    for (let i = 0; i < bytes.length; ++i) bytes[i] = Math.floor(Math.random() * 256);
  }
  let key = "";
  for (const byte of bytes) key += byte.toString(16).padStart(2, "0");
  return /^0{32}$/.test(key) ? "0".repeat(31) + "1" : key;
}
function irgAuthorityValid(value) {
  return typeof value === "string" && /^[a-f0-9]{32}$/.test(value) && !/^0{32}$/.test(value);
}
function irgPhaseLabel(value) {
  return t(value === 10 ? "control_irg_phase_terminal" :
    value === 2 ? "control_irg_phase_queued" : "control_irg_phase_running");
}
function irgOutcomeLabel(value) {
  const name = ["pending", "completed", "cancelled", "failed", "uncertain"][value] || "uncertain";
  return t("control_irg_outcome_" + name);
}
function irgVolumeText(value) {
  return value == null ? t("control_irg_volume_unknown") : String(value) + " uL";
}
function irgErrorText(error) {
  const base = error && error.message ? String(error.message) : String(error || "");
  if (error && error.body) {
    if (typeof error.body.reason === "string") return base + ": " + error.body.reason;
    if (typeof error.body.error === "string" && base.indexOf(error.body.error) < 0) return base + ": " + error.body.error;
  }
  return base;
}
async function irgBounded(request) {
  const controller = new AbortController();
  let deadline;
  try {
    const timeout = new Promise((resolve, reject) => {
      deadline = setTimeout(() => { controller.abort(); reject(new Error("timeout")); }, 3000);
    });
    return await Promise.race([request(controller.signal), timeout]);
  } finally { clearTimeout(deadline); }
}
/* Reviewed live manual lifecycle for one eligible target. It only uses the
 * frozen configured zone/revision and the configured manual policy. */
function renderOwnerIrg(el, group, projection, activity, reasonId) {
  const title = document.createElement("strong");
  title.textContent = t("control_irg_title");
  el.appendChild(title);
  const status = document.createElement("p");
  if (projection.state === "eligible") status.textContent = t("control_irg_eligible");
  else if (projection.state === "unsupported") {
    status.textContent = t("control_irg_grouped_unsupported") + ": " + t(projection.reason);
  } else {
    status.textContent = t(projection.state === "unavailable" ? "control_irg_unavailable" : "control_irg_ineligible") +
      ": " + t(projection.reason);
  }
  el.appendChild(status);
  if (projection.state === "eligible") {
    const facts = document.createElement("dl");
    facts.className = "debug-dl";
    appendRun(facts, t("control_irg_dose"), projection.dose + " uL");
    appendRun(facts, t("control_irg_basis"), projection.basis === 0
      ? t("control_irg_basis_zone") : t("control_irg_basis_plant"));
    appendRun(facts, t("control_irg_max_runtime"), projection.runtime + " us");
    appendRun(facts, t("control_irg_volume_limit"), projection.ceiling + " uL");
    el.appendChild(facts);
    const gates = document.createElement("ul");
    gates.className = "control-irg-gates";
    const addGate = (key, ok) => {
      const item = document.createElement("li");
      item.textContent = t(key) + ": " + t(ok === true ? "control_irg_gate_ok" :
        ok === false ? "control_irg_gate_blocked" : "control_irg_gate_unknown");
      gates.appendChild(item);
    };
    addGate("control_irg_gate_revision", true);
    addGate("control_irg_gate_flowers", true);
    addGate("control_irg_gate_manual", true);
    addGate("control_irg_gate_volume", true);
    addGate("control_irg_gate_grouped", true);
    addGate("control_irg_gate_enabled", projection.enabled === 1 ? true :
      projection.enabled === 0 ? false : null);
    el.appendChild(gates);
  }
  const live = projection.state === "eligible" && activity && irgU64(activity.revision);
  const note = document.createElement("p");
  note.textContent = t(live ? "control_irg_start_note" : "control_irg_readonly_note");
  el.appendChild(note);
  if (group.length > 1 && projection.state === "eligible") {
    const duplicate = document.createElement("p");
    duplicate.textContent = t("control_irg_duplicate_note");
    el.appendChild(duplicate);
  }
  if (!live) {
    const reason = projection.state === "eligible" ? note : status;
    reason.id = reasonId;
    reason.setAttribute("tabindex", "0");
    const control = document.createElement("button");
    control.type = "button";
    control.disabled = true;
    control.setAttribute("aria-describedby", reasonId);
    control.textContent = projection.grouped
      ? t("control_irg_grouped_unsupported") : t("control_irg_readonly_control");
    el.appendChild(control);
    return;
  }

  const zone = group[0], revision = activity.revision;
  const actions = document.createElement("div");
  actions.className = "debug-actions";
  el.appendChild(actions);
  const statusLine = document.createElement("p");
  statusLine.setAttribute("role", "status");
  statusLine.setAttribute("aria-live", "polite");
  statusLine.setAttribute("tabindex", "-1");
  statusLine.tabIndex = -1;
  el.appendChild(statusLine);

  let phase = "idle", attempt = null, view = null, noteText = "";
  let intent = null, intentRaw = null, storageFault = false;
  try {
    intentRaw = localStorage.getItem(WATERING_INTENT);
    intent = readWateringIntent(intentRaw);
    if (intent) {
      attempt = intent.body;
      phase = intent.body.zone_id !== zone.id ? "blocked" : intent.id ? "accepted" : intent.rejected ? "rejected" : "unknown";
      if (phase === "accepted") view = { id: intent.id, zone_id: intent.body.zone_id, phase: intent.terminal ? 10 : null };
    }
  } catch (e) { storageFault = true; phase = "rejected"; noteText = irgErrorText(e); }
  const owns = () => !disposed && localStorage.getItem(WATERING_INTENT) === intentRaw;
  const persist = next => {
    if (!owns()) throw new Error(t("watering_intent_changed"));
    const raw = JSON.stringify(next);
    localStorage.setItem(WATERING_INTENT, raw);
    intentRaw = raw;
    intent = next;
    for (const listener of controlIntentListeners) if (listener !== syncIntent) listener();
  };
  let cancelSent = false;
  let observationFresh = false;
  let pollTimer = null, pollGeneration = 0, pollCount = 0, disposed = false, startPending = false;
  let pollController = null;
  const dispose = () => {
    disposed = true;
    ++pollGeneration;
    if (pollTimer !== null) { clearTimeout(pollTimer); pollTimer = null; }
    if (pollController) pollController.abort();
    controlIntentListeners.delete(syncIntent);
    if (typeof window !== "undefined") window.removeEventListener("storage", onStorage);
    document.removeEventListener("visibilitychange", onVisibility);
    safetyAbort.listeners.delete(onAbort);
  };
  if (activity.register) activity.register(dispose);

  const draw = () => {
    if (disposed) return;
    const focused = Array.from(actions.children).find(node => node === document.activeElement);
    const focusedText = focused && focused.textContent;
    actions.innerHTML = "";
    const add = (key, handler) => {
      const button = document.createElement("button");
      button.type = "button";
      button.disabled = false;
      button.textContent = t(key);
      button.addEventListener("click", handler);
      actions.appendChild(button);
      return button;
    };
    if (phase === "idle" && !storageFault) add("control_irg_start", () => openDialog());
    else if (phase === "unknown" && intent && !intent.terminal && intent.body.zone_id === zone.id) add("control_irg_retry", () => { if (phase === "unknown" && attempt) dispatch(attempt); });
    if (phase === "accepted" && view) {
      if (observationFresh && view.phase === 2 && !cancelSent && irgAuthorityValid(view.authority)) {
        add("control_irg_cancel_queued", cancelQueued);
      }
    }
    if (intent && intent.body.zone_id === zone.id && !startPending &&
        (phase === "rejected" && intent.ambiguous === false && !intent.in_flight ||
         phase === "accepted" && intent.terminal === true && observationFresh)) {
      add("watering_new_request", retireIntent);
    }
    const parts = [];
    if (phase === "idle") parts.push(t("control_irg_idle"));
    else if (phase === "dispatching") parts.push(t("control_irg_dispatching"));
    else if (phase === "unknown") parts.push(t("control_irg_unknown"));
    else if (phase === "rejected") parts.push(t("control_irg_rejected"));
    else if (phase === "blocked") parts.push(t("watering_pending_intent"));
    else if (phase === "accepted") {
      parts.push(t("control_irg_accepted"));
      if (view) {
        if (view.phase !== null) parts.push(t("control_irg_phase") + ": " + irgPhaseLabel(view.phase));
        parts.push(t("control_irg_outcome") + ": " + irgOutcomeLabel(view.outcome));
        parts.push(t("control_irg_requested") + ": " + irgVolumeText(view.requested_ul));
        parts.push(t("control_irg_measured") + ": " + irgVolumeText(view.common_meter_ul));
        parts.push(t("control_irg_uncertain_volume") + ": " + irgVolumeText(view.uncertain_ul));
      }
    }
    if (attempt) parts.push(t("control_irg_key_label") + ": " + attempt.idempotency_key);
    if (noteText) parts.push(noteText);
    statusLine.textContent = parts.join(" | ");
    if (focused) {
      const replacement = Array.from(actions.children).find(node => node.textContent === focusedText);
      const target = replacement || statusLine;
      if (typeof target.focus === "function") target.focus();
    }
  };
  const syncIntent = () => {
    if (disposed) return;
    invalidateStart();
    ++pollGeneration;
    if (pollTimer !== null) clearTimeout(pollTimer);
    pollTimer = null;
    if (pollController) pollController.abort();
    observationFresh = false; cancelSent = false; view = null; attempt = null; noteText = "";
    try {
      intentRaw = localStorage.getItem(WATERING_INTENT);
      intent = readWateringIntent(intentRaw);
      storageFault = false;
      if (!intent) phase = "idle";
      else if (intent.body.zone_id !== zone.id) phase = "blocked";
      else {
        attempt = intent.body;
        phase = intent.id ? "accepted" : intent.rejected ? "rejected" : "unknown";
        if (intent.id) view = { id: intent.id, zone_id: zone.id, phase: intent.terminal ? 10 : null };
      }
    } catch (e) { storageFault = true; phase = "rejected"; intent = null; noteText = irgErrorText(e); }
    draw();
    if (phase === "accepted") schedulePoll();
  };
  const onStorage = event => { if (!event.key || event.key === WATERING_INTENT) syncIntent(); };
  const retireIntent = async () => {
    if (disposed || startPending || !intent || intent.body.zone_id !== zone.id || !owns() ||
        !(phase === "rejected" && intent.rejected === true && intent.ambiguous === false && !intent.in_flight ||
          phase === "accepted" && intent.terminal === true && observationFresh)) return;
    const expected = intent, raw = intentRaw;
    startPending = true; draw();
    try {
      const result = await irgBounded(signal => getJson("/operations/authority", { signal }));
      if (disposed || intent !== expected || intentRaw !== raw || !owns() ||
          !irgAuthorityValid(expected.authority) || !result || result.identity !== expected.authority) throw new Error(t("watering_provenance_blocked"));
      localStorage.removeItem(WATERING_INTENT);
      syncIntent();
      for (const listener of controlIntentListeners) if (listener !== syncIntent) listener();
    } catch (e) { if (!disposed && intent === expected && intentRaw === raw && owns()) { noteText = irgErrorText(e); draw(); } }
    finally { startPending = false; if (!disposed) draw(); }
  };
  const POLL_LIMIT = 300;
  const accept = (value, duplicate) => {
    phase = "accepted";
    view = value;
    observationFresh = true;
    pollCount = 0;
    noteText = duplicate ? t("control_irg_duplicate") : "";
    cancelSent = false;
    draw();
    if (value.phase !== 10) schedulePoll();
  };
  const schedulePoll = () => {
    if (disposed || phase !== "accepted" || !view || (view.phase === 10 && observationFresh)) return;
    if (pollTimer !== null) { clearTimeout(pollTimer); pollTimer = null; }
    if (document.hidden === true) { observationFresh = false; noteText = t("control_irg_poll_hidden"); draw(); return; }
    if (pollCount >= POLL_LIMIT) { observationFresh = false; noteText = t("control_irg_poll_paused"); draw(); return; }
    pollTimer = setTimeout(runPoll, 2000);
  };
  const runPoll = async () => {
    pollTimer = null;
    if (disposed || phase !== "accepted" || !view) return;
    if (document.hidden === true) { observationFresh = false; noteText = t("control_irg_poll_hidden"); draw(); return; }
    ++pollCount;
    const generation = ++pollGeneration, id = view.id, zoneId = view.zone_id;
    const controller = new AbortController();
    pollController = controller;
    let deadline;
    try {
      const timeout = new Promise((resolve, reject) => { deadline = setTimeout(() => { controller.abort(); reject(new Error("timeout")); }, 3000); });
      const next = await Promise.race([getJson("/operations?id=" + encodeURIComponent(id), { signal: controller.signal }), timeout]);
      if (disposed || generation !== pollGeneration || phase !== "accepted" || !view || view.id !== id) return;
      if (!next || next.id !== id || next.zone_id !== zoneId || !Number.isInteger(next.phase) ||
          !intent || intent.body.zone_id !== zone.id || !wateringViewMatches(next, intent) ||
          (intent.terminal === true && next.phase !== 10)) {
        observationFresh = false; noteText = t("control_irg_poll_failed");
        draw();
        schedulePoll();
        return;
      }
      persist({ ...intent, id: next.id, terminal: next.phase === 10, rejected: false,
        transport_version: 1, ambiguous: false, in_flight: false });
      view = next;
      observationFresh = true;
      if (next.phase === 10) noteText = "";
      else if (!cancelSent) noteText = "";
      draw();
      if (next.phase !== 10) schedulePoll();
    } catch (e) {
      if (disposed || generation !== pollGeneration || phase !== "accepted") return;
      observationFresh = false; noteText = t("control_irg_poll_failed") + " " + irgErrorText(e);
      draw();
      schedulePoll();
    } finally {
      clearTimeout(deadline);
      if (pollController === controller) pollController = null;
    }
  };
  const dispatch = async candidate => {
    if (disposed || attempt !== candidate || !intent || intent.body !== candidate || intent.terminal === true || !owns()) return;
    let expected = intent, raw = intentRaw;
    const current = () => !disposed && attempt === candidate && intent === expected && intentRaw === raw && owns() && intent.terminal !== true;
    const abortGeneration = safetyAbort.generation;
    phase = "dispatching"; noteText = "";
    draw();
    let posted = false, previouslyAmbiguous = true;
    try {
      if (!intent || !irgAuthorityValid(intent.authority) || !owns() || safetyAbort.pending) throw new Error(t("watering_provenance_blocked"));
      const authority = await irgBounded(signal => getJson("/operations/authority", { signal }));
      if (!current()) { if (!disposed && !owns()) syncIntent(); return; }
      if (safetyAbort.pending || abortGeneration !== safetyAbort.generation) {
        phase = "unknown"; draw();
        return;
      }
      if (!authority || authority.identity !== intent.authority) throw new Error(t("watering_provenance_blocked"));
      previouslyAmbiguous = intent.ambiguous !== false || intent.in_flight === true;
      persist({ ...intent, rejected: false, in_flight: true, transport_version: 1 });
      expected = intent; raw = intentRaw;
      posted = true;
      const result = await irgBounded(signal => postJson("/operations/start", candidate, { signal }));
      if (!current()) { if (!disposed && !owns()) syncIntent(); return; }
      if (!result || typeof result.id !== "string" || !/^[1-9][0-9]*$/.test(result.id) ||
          result.zone_id !== candidate.zone_id || result.client_key !== candidate.idempotency_key ||
          !Number.isInteger(result.phase) || !wateringViewMatches(result, intent) || (intent.id && intent.id !== result.id)) {
        phase = "unknown";
        noteText = "";
        draw();
        return;
      }
      persist({ ...intent, id: result.id, terminal: result.phase === 10, rejected: false, ambiguous: false, in_flight: false });
      accept(result, result.duplicate === true);
    } catch (e) {
      if (!current()) { if (!disposed && !owns()) syncIntent(); return; }
      const refusals = ["invalid_request", "invalid_state", "queue_full", "expired", "outside_window", "suspended",
        "budget_profile_unavailable", "water_inventory_unknown", "insufficient_water", "rolling_cap_exceeded", "minimum_interval_pending"];
      const definite = posted && !previouslyAmbiguous && !intent.id && (e.status === 400 || e.status === 409) &&
        e.body && e.body.layer !== "transport" && typeof e.body.ready === "boolean" &&
        typeof e.body.durable === "boolean" && refusals.includes(e.body.error);
      if (posted && owns()) persist({ ...intent, rejected: !!definite, ambiguous: !definite, in_flight: false });
      phase = definite ? "rejected" : "unknown";
      noteText = irgErrorText(e);
      draw();
    }
  };
  const cancelQueued = async () => {
    if (disposed || phase !== "accepted" || !intent || intent.body.zone_id !== zone.id || !owns() || !view || !observationFresh || view.phase !== 2 || cancelSent ||
        !irgAuthorityValid(view.authority)) return;
    const id = view.id, authority = view.authority, key = intent.body.idempotency_key,
      revision = intent.body.expected_revision;
    const current = () => !disposed && phase === "accepted" && view && view.phase !== 10 && view.id === id &&
      intent && cancelSent && intent.body.zone_id === zone.id && intent.body.idempotency_key === key &&
      intent.body.expected_revision === revision && intent.authority === authority &&
      wateringViewMatches(view, intent) && owns();
    cancelSent = true;
    noteText = t("control_irg_cancel_queued_pending");
    draw();
    try {
      const result = await irgBounded(signal => postJson("/operations/cancel-queued", { authority, id }, { signal }));
      if (!current()) return;
      if (!result || result.authority !== authority || result.id !== id ||
          result.queued_cancellation !== "committed") throw new Error("ambiguous");
      noteText = t("control_irg_cancel_queued_committed");
    } catch (e) {
      if (current()) {
        noteText = t("control_irg_cancel_queued_unknown") + " " + irgErrorText(e);
      }
    }
    if (!disposed) { draw(); schedulePoll(); }
  };
  let invalidateStart = () => {};
  const openDialog = () => {
    if (disposed || phase !== "idle" || startPending || safetyAbort.pending || storageFault || !owns()) return;
    const abortGeneration = safetyAbort.generation;
    const invoker = actions.querySelector("button");
    const candidate = { zone_id: zone.id, expected_revision: revision, idempotency_key: irgIdempotencyKey() };
    const multiplier = projection.basis === 1 ? BigInt(zone.plant_count) : BigInt(1);
    const effective = (BigInt(projection.dose) * multiplier).toString();
    const dialog = document.createElement("dialog");
    dialog.setAttribute("role", "dialog");
    dialog.setAttribute("aria-modal", "false");
    dialog.setAttribute("aria-label", t("control_irg_confirm_title"));
    const heading = document.createElement("strong");
    heading.textContent = t("control_irg_confirm_title");
    dialog.appendChild(heading);
    const explanation = document.createElement("p");
    explanation.textContent = t("control_irg_confirm_explain");
    dialog.appendChild(explanation);
    const summary = document.createElement("dl");
    summary.className = "debug-dl";
    appendRun(summary, t("control_irg_dose"), projection.dose + " uL");
    appendRun(summary, t("control_irg_basis"), projection.basis === 0
      ? t("control_irg_basis_zone") : t("control_irg_basis_plant"));
    appendRun(summary, t("control_irg_effective_dose"), effective + " uL");
    appendRun(summary, t("control_irg_max_runtime"), projection.runtime + " us");
    appendRun(summary, t("control_irg_volume_limit"), projection.ceiling + " uL");
    appendRun(summary, t("control_owner_revision"), revision);
    appendRun(summary, t("control_irg_key_label"), candidate.idempotency_key);
    dialog.appendChild(summary);
    const confirm = document.createElement("button");
    confirm.type = "button";
    confirm.textContent = t("control_irg_confirm_start");
    const cancel = document.createElement("button");
    cancel.type = "button";
    cancel.textContent = t("control_irg_cancel_start");
    dialog.appendChild(confirm);
    dialog.appendChild(cancel);
    const restoreFocus = () => {
      const attached = invoker && invoker.isConnected !== false && (invoker.parentNode || invoker.parent);
      const target = attached && invoker.disabled !== true && typeof invoker.focus === "function" ? invoker : statusLine;
      if (target && typeof target.focus === "function") target.focus();
    };
    let dialogOpen = true;
    const dismiss = (restore = true) => {
      if (!dialogOpen) return;
      dialogOpen = false;
      invalidateStart = () => {};
      if (dialog.close) dialog.close();
      dialog.remove();
      if (restore) restoreFocus();
    };
    invalidateStart = () => dismiss(false);
    cancel.addEventListener("click", () => dismiss());
    dialog.addEventListener("cancel", event => {
      if (event && event.preventDefault) event.preventDefault();
      dismiss();
    });
    dialog.addEventListener("keydown", event => {
      if (event.key === "Escape" || event.key === "Esc") {
        if (event.preventDefault) event.preventDefault();
        if (event.stopPropagation) event.stopPropagation();
        dismiss();
        return;
      }
    });
    confirm.addEventListener("click", async () => {
      if (!dialogOpen || phase !== "idle" || startPending || disposed || safetyAbort.pending || abortGeneration !== safetyAbort.generation || !owns()) return;
      startPending = true;
      dismiss(false);
      if (typeof statusLine.focus === "function") statusLine.focus();
      let pending;
      const raw = intentRaw;
      try {
        const authority = await irgBounded(signal => getJson("/operations/authority", { signal }));
        if (disposed) return;
        if (intentRaw !== raw || phase !== "idle" || !owns()) { if (!owns()) syncIntent(); return; }
        if (safetyAbort.pending || abortGeneration !== safetyAbort.generation ||
            !authority || !irgAuthorityValid(authority.identity)) throw new Error(t("watering_provenance_blocked"));
        persist({ authority: authority.identity, transport_version: 1, ambiguous: false, in_flight: false, body: candidate });
        attempt = candidate;
        pending = dispatch(candidate);
      } catch (e) { if (!disposed && intentRaw === raw && phase === "idle" && owns()) { noteText = irgErrorText(e); draw(); } return; }
      finally { if (!pending) startPending = false; }
      if (typeof statusLine.focus === "function") statusLine.focus();
      try { await pending; }
      finally { startPending = false; if (!disposed) draw(); }
    });
    el.appendChild(dialog);
    if (dialog.show) dialog.show();
    else dialog.setAttribute("open", "");
    if (typeof cancel.focus === "function") cancel.focus();
  };
  const onVisibility = () => {
    if (document.hidden) { observationFresh = false; ++pollGeneration; if (pollController) pollController.abort(); if (pollTimer !== null) clearTimeout(pollTimer); pollTimer = null; draw(); }
    else if (phase === "accepted" && view && (view.phase !== 10 || !observationFresh)) { pollCount = 0; schedulePoll(); }
  };
  const onAbort = () => { if (safetyAbort.pending) invalidateStart(); };
  document.addEventListener("visibilitychange", onVisibility);
  safetyAbort.listeners.add(onAbort);
  controlIntentListeners.add(syncIntent);
  if (typeof window !== "undefined") window.addEventListener("storage", onStorage);
  draw();
  if (phase === "accepted") schedulePoll();
}

async function loadControl() {
  const generation = ++controlLoad;
  stopControlLive();
  stopControlLive = () => {};
  const el = document.getElementById("control-content");
  try {
    const owner = await getJson("/config/owner");
    if (generation !== controlLoad) return;
    if (!owner || typeof owner.attached !== "boolean") {
      throw new Error(t("control_owner_missing"));
    }
    if (owner.attached || owner.available !== false || owner.durable !== false) {
      renderOwnerControl(el, owner);
      return;
    }
    const [control, wateringStatus, network] = await Promise.all([
      getJson("/control"),
      getJson("/watering/status"),
      getJson("/network"),
    ]);
    if (generation !== controlLoad) return;
    setState({ control: control, wateringStatus: wateringStatus, network: network });
    renderControl(document.getElementById("control-content"), control, wateringStatus, network);
  } catch (e) {
    if (generation !== controlLoad) return;
    renderOwnerControl(el, null);
    el.appendChild(errorText(e));
  }
}

function renderOwnerControl(el, initialOwner) {
  el.innerHTML = "";
  const card = document.createElement("div");
  card.className = "config-card";
  el.appendChild(card);
  const heading = document.createElement("h3");
  heading.textContent = t("control_owner_title");
  // Safe programmatic focus target when the invoking control is no longer present.
  heading.setAttribute("tabindex", "-1");
  heading.tabIndex = -1;
  card.appendChild(heading);
  const notice = document.createElement("p");
  notice.textContent = t("control_owner_notice");
  card.appendChild(notice);
  const feedback = document.createElement("p");
  feedback.setAttribute("role", "alert");
  card.appendChild(feedback);
  const facts = document.createElement("dl");
  facts.className = "debug-dl";
  card.appendChild(facts);
  let owner = initialOwner, run = null, pending = false, readable = false, choosing = false, recoverySupported = false;
  let receivedAt = null, expiry = null, lastSnapshot = state.snapshot;
  let readGeneration = 0, readController = null, disposed = false;
  let invalidateConfirmation = () => {};
  function invalidateRead() {
    ++readGeneration;
    readable = false;
    receivedAt = null;
    clearTimeout(expiry);
    if (readController) { readController.abort(); readController = null; pending = false; }
  }
  const freshRead = () => readable && !safetyAbort.pending && snapshotFresh() && receivedAt !== null &&
    performance.now() >= receivedAt && performance.now() - receivedAt < 6000;
  const u64 = value => typeof value === "string" && /^(0|[1-9][0-9]{0,19})$/.test(value) &&
    BigInt(value) <= 18446744073709551615n;
  const button = (key, action) => {
    const b = document.createElement("button");
    b.type = "button";
    b.textContent = t(key);
    b.addEventListener("click", action);
    card.appendChild(b);
    return b;
  };
  const reason = e => e.body && e.body.reason ? e.message + ": " + e.body.reason : e.message;
  const operations = document.createElement("a");
  operations.href = "#watering";
  operations.textContent = t("control_owner_operations");
  card.appendChild(operations);
  /* Read-only commissioned target list. It never enables, starts or edits. */
  const tree = document.createElement("section");
  tree.className = "control-tree";
  card.appendChild(tree);
  let treeController = null, treeGeneration = 0;
  const treeLifecycles = new Set();
  const disposeTree = () => {
    for (const cleanup of [...treeLifecycles]) cleanup();
    treeLifecycles.clear();
  };
  async function loadTree() {
    const generation = ++treeGeneration;
    const targetRevision = owner && owner.revision;
    disposeTree();
    if (!u64(targetRevision)) {
      tree.innerHTML = "";
      const p = document.createElement("p");
      p.textContent = t("control_tree_unavailable");
      tree.appendChild(p);
      return;
    }
    if (treeController) treeController.abort();
    treeController = new AbortController();
    tree.innerHTML = "";
    const loading = document.createElement("p");
    loading.textContent = t("control_tree_loading");
    tree.appendChild(loading);
    try {
      const zones = [];
      let offset = 0, total;
      do {
        const page = await getJson("/config/owner/zones?offset=" + offset +
          "&expected_revision=" + encodeURIComponent(targetRevision), { signal: treeController.signal });
        if (generation !== treeGeneration || disposed) return;
        if (!page || page.available !== true || page.revision !== targetRevision || page.offset !== offset ||
            !Number.isInteger(page.total) || page.total < 0 || page.total > 36 ||
            (total !== undefined && page.total !== total) || !Array.isArray(page.zones) ||
            page.zones.length > 4 || offset + page.zones.length > page.total) throw new Error("bad page");
        total = page.total;
        for (const zone of page.zones) {
          if (!zone || !u64(zone.id) || zone.id === "0" ||
              !Number.isInteger(zone.pc_serial) || zone.pc_serial < 1 ||
              !Number.isInteger(zone.vc_serial) || zone.vc_serial < 0 ||
              !Number.isInteger(zone.outlet) || zone.outlet < 0 || zone.outlet > 3 ||
              !Number.isInteger(zone.plant_count) || zone.plant_count < 0 || zone.plant_count > 255) {
            throw new Error("bad zone");
          }
          zones.push(zone);
        }
        const end = offset + page.zones.length;
        if (page.next_offset !== (end === total ? null : end)) throw new Error("bad continuation");
        offset = page.next_offset;
      } while (offset !== null);
      if (generation !== treeGeneration || disposed) return;
      tree.innerHTML = "";
      const title = document.createElement("h4");
      title.textContent = t("control_tree_title");
      tree.appendChild(title);
      if (!zones.length) {
        const p = document.createElement("p");
        p.textContent = t("control_tree_empty");
        tree.appendChild(p);
        return;
      }
      const list = document.createElement("ul");
      const activity = {
        revision: targetRevision,
        register: cleanup => {
          if (disposed) { cleanup(); return () => {}; }
          treeLifecycles.add(cleanup);
          return () => treeLifecycles.delete(cleanup);
        },
      };
      for (const [index, group] of irgTargetGroups(zones).entries()) {
        const zone = group[0];
        const projection = irgProjection(group);
        const item = document.createElement("li");
        item.className = "control-target";
        const vc = zone.vc_serial === 0 ? t("control_tree_line_only") : String(zone.vc_serial);
        if (projection.grouped || projection.uniqueIds.length > 1) {
          const outlets = [...new Set(group.flatMap(irgOutlets))];
          const plants = [...new Set(group.map(entry => entry.plant_count))];
          const pcs = [...new Set(group.map(entry => entry.pc_serial))];
          item.textContent = controlFormat("control_target_grouped", {
            targets: t("control_irg_targets"), ids: projection.uniqueIds.join(", "),
            pcs: pcs.join(", "), vc, outlets: outlets.join(", "), plants: plants.join(", "),
          });
        } else {
          item.textContent = controlFormat("control_target_line", {
            id: zone.id, pc: zone.pc_serial, vc, outlet: zone.outlet, plants: zone.plant_count,
          });
        }
        const irg = document.createElement("div");
        irg.className = "control-irg";
        renderOwnerIrg(irg, group, projection, activity, "control-irg-reason-" + index);
        item.appendChild(irg);
        list.appendChild(item);
      }
      tree.appendChild(list);
    } catch (e) {
      if (generation !== treeGeneration || disposed) return;
      tree.innerHTML = "";
      const p = document.createElement("p");
      p.textContent = t("control_tree_unavailable");
      tree.appendChild(p);
    }
  }
  const refresh = button("control_owner_read", () => read());
  const close = button("control_owner_close", () => deliberate(true, false, close));
  const open = button("control_owner_open", () => deliberate(false, false, open));
  const recover = button("control_owner_recover", () => deliberate(false, true, recover));
  function update() {
    if (readable && !freshRead()) readable = false;
    facts.innerHTML = "";
    appendRun(facts, t("control_owner_phase"), readable ? run.phase : t("status_unavailable"));
    appendRun(facts, t("control_owner_revision"), readable ? owner.revision : null);
    appendRun(facts, t("control_owner_restart"), readable && run.close && typeof run.close.desired_enable_on_restart === "boolean"
      ? String(run.close.desired_enable_on_restart) : null);
    appendRun(facts, t("control_owner_recovered"), readable && typeof run.recovered === "boolean" ? String(run.recovered) : null);
    close.disabled = choosing || pending || !readable || run.phase !== "open" || run.owned !== true || run.revoked !== false;
    open.disabled = choosing || pending || !readable || run.revoked !== false ||
      !(run.phase === "bootstrap" || (run.phase === "closed" && run.closed_eligibility === true));
    recover.disabled = choosing || pending || !readable || !recoverySupported || run.phase !== "suspended" ||
      run.owned !== false || run.revoked !== false || !u64(run.run_token_highwater) || run.run_token_highwater === "0" ||
      !u64(run.operation_id_highwater);
    refresh.disabled = choosing || pending;
  }
  async function read() {
    if (pending || safetyAbort.pending || disposed) return;
    if (!snapshotFresh()) { readable = false; update(); return; }
    clearTimeout(expiry);
    pending = true;
    readable = false;
    update();
    const controller = new AbortController();
    const generation = ++readGeneration;
    readController = controller;
    const timeout = setTimeout(() => controller.abort(), 6000);
    try {
      const [config, view] = await Promise.all([getJson("/config/owner", { signal: controller.signal }),
        getJson("/control/run", { signal: controller.signal })]);
      if (disposed || generation !== readGeneration) return;
      if (config.attached !== true || !(config.available === true || config.durable === true) || typeof config.revision !== "string" ||
          !/^(0|[1-9][0-9]{0,19})$/.test(config.revision) ||
          BigInt(config.revision) > 18446744073709551615n || view.state_unavailable !== false || !view.run ||
          !["bootstrap", "open", "closed", "suspended", "revoked"].includes(view.run.phase)) {
        throw new Error(t("control_owner_missing"));
      }
      owner = config;
      run = view.run;
      recoverySupported = view.recovery_supported === true;
      receivedAt = performance.now();
      readable = true;
      expiry = setTimeout(() => { readable = false; update(); }, 6000);
    } catch (e) {
      if (disposed || generation !== readGeneration) return;
      feedback.textContent = (feedback.textContent ? feedback.textContent + "\n" : "") +
        t("control_owner_uncertain") + " " + reason(e);
    } finally {
      clearTimeout(timeout); controller.abort();
      if (!disposed && generation === readGeneration) { readController = null; pending = false; update(); }
    }
  }
  function deliberate(isClose, isRecovery = false, invoker = null) {
    if (disposed) return;
    update();
    if ((isRecovery ? recover : isClose ? close : open).disabled) return;
    invoker = invoker || (isRecovery ? recover : isClose ? close : open);
    choosing = true;
    update();
    const revision = owner.revision;
    const abortGeneration = safetyAbort.generation;
    const token = run.run_token_highwater, highwater = run.operation_id_highwater;
    const dialog = document.createElement("dialog");
    dialog.setAttribute("role", "dialog");
    dialog.setAttribute("aria-modal", "false");
    dialog.setAttribute("aria-label", t(isRecovery ? "control_owner_recover" : isClose ? "control_owner_close" : "control_owner_open"));
    const explanation = document.createElement("p");
    explanation.textContent = t(isRecovery ? "control_owner_recover_explain" : isClose ? "control_owner_close_explain" : "control_owner_open_explain") +
      " " + t("control_owner_revision") + ": " + revision;
    if (isRecovery) explanation.textContent += " / " + t("control_owner_run_token") + ": " + token +
      " / " + t("control_owner_operation_highwater") + ": " + highwater;
    dialog.appendChild(explanation);
    const label = document.createElement("label");
    const labelText = document.createElement("span");
    labelText.textContent = t(isRecovery ? "control_owner_recover_choice" : isClose ? "control_owner_choice" : "control_owner_enable_choice");
    label.appendChild(labelText);
    const choice = document.createElement(isClose ? "select" : "input");
    choice.setAttribute("aria-label", labelText.textContent);
    if (isClose) {
      for (const [value, key] of [["", "control_owner_choose"], ["false", "control_owner_disabled"], ["true", "control_owner_enabled"]]) {
        const option = document.createElement("option");
        option.value = value;
        option.textContent = t(key);
        choice.appendChild(option);
      }
      choice.value = "";
    } else { choice.type = "checkbox"; choice.checked = false; }
    label.appendChild(choice);
    dialog.appendChild(label);
    const confirm = document.createElement("button");
    confirm.type = "button";
    confirm.textContent = t(isRecovery ? "control_owner_recover_confirm" : "control_owner_confirm");
    confirm.disabled = true;
    const invalidation = document.createElement("p");
    invalidation.setAttribute("role", "alert");
    dialog.appendChild(invalidation);
    // Default focus is the non-destructive Cancel action, never Confirm.
    let cancel = null, dialogOpen = false;
    const restoreFocus = () => {
      const attached = invoker && invoker.isConnected !== false && (invoker.parentNode || invoker.parent);
      const target = attached && invoker.disabled !== true && typeof invoker.focus === "function" ? invoker : heading;
      if (target && typeof target.focus === "function") target.focus();
    };
    const dismiss = () => {
      if (!dialogOpen) return;
      dialogOpen = false;
      if (dialog.close) dialog.close();
      dialog.remove();
      choosing = false;
      invalidateConfirmation = () => {};
      update();
      restoreFocus();
    };
    invalidateConfirmation = () => {
      confirm.disabled = true;
      choice.disabled = true;
      invalidation.textContent = t("control_confirmation_invalidated");
      if (dialogOpen && cancel && (document.activeElement === confirm || document.activeElement === choice) &&
          typeof cancel.focus === "function") cancel.focus();
    };
    choice.addEventListener("change", () => {
      confirm.disabled = abortGeneration !== safetyAbort.generation ||
        (isClose ? !["true", "false"].includes(choice.value) : choice.checked !== true);
    });
    dialog.addEventListener("cancel", event => {
      if (event && event.preventDefault) event.preventDefault();
      dismiss();
    });
    dialog.addEventListener("keydown", event => {
      if (event.key === "Escape" || event.key === "Esc") {
        if (event.preventDefault) event.preventDefault();
        if (event.stopPropagation) event.stopPropagation();
        dismiss();
        return;
      }
    });
    cancel = document.createElement("button");
    cancel.type = "button";
    cancel.textContent = t("control_owner_cancel");
    cancel.addEventListener("click", dismiss);
    confirm.addEventListener("click", async () => {
      update();
      if (disposed || confirm.disabled || pending || !readable || safetyAbort.pending ||
          abortGeneration !== safetyAbort.generation || owner.revision !== revision) return;
      confirm.disabled = true;
      const body = isRecovery ? { expected_revision: revision, expected_run_token: token, expected_operation_highwater: highwater } :
        isClose ? { expected_revision: revision, desired_enable_on_restart: choice.value === "true" } :
        { expected_revision: revision, explicit_enable: true };
      dismiss();
      pending = true;
      readable = false;
      update();
      try {
        const result = await postJson(isRecovery ? "/control/recover" : isClose ? "/control/clean-close" : "/control/clean-open", body);
        feedback.textContent = result.transition_acknowledged === true ? t(isRecovery ? "control_owner_recover_ack" : "control_owner_ack") :
          t("control_owner_uncertain") + " " + (result.reason || "");
      } catch (e) { feedback.textContent = reason(e) + " " + t("control_owner_uncertain"); }
      finally {
        pending = false;
        if (abortGeneration === safetyAbort.generation) await read();
        else update();
      }
    });
    dialog.appendChild(confirm);
    dialog.appendChild(cancel);
    card.appendChild(dialog);
    // Non-modal: global ABORT must remain accessible during a deliberate choice.
    dialogOpen = true;
    if (dialog.show) dialog.show();
    else dialog.setAttribute("open", "");
    if (typeof cancel.focus === "function") cancel.focus();
  }
  const unsubscribe = subscribe(() => {
    if (!snapshotFresh()) { invalidateRead(); update(); }
    else if (state.snapshot !== lastSnapshot) {
      lastSnapshot = state.snapshot;
      if (!choosing && !pending) read();
    }
  });
  let abortGeneration = safetyAbort.generation;
  const onAbort = () => {
    if (abortGeneration !== safetyAbort.generation) {
      abortGeneration = safetyAbort.generation;
      invalidateRead();
      invalidateConfirmation();
    }
    update();
  };
  safetyAbort.listeners.add(onAbort);
  stopControlLive = () => {
    disposed = true; ++treeGeneration;
    if (treeController) { treeController.abort(); treeController = null; }
    disposeTree();
    invalidateRead(); update(); unsubscribe(); safetyAbort.listeners.delete(onAbort);
  };
  update();
  if (initialOwner) read();
  loadTree();
}

function renderControl(el, control, wateringStatus, network) {
  el.innerHTML = "";
  // No authoritative bounded raw-output capability exists; never substitute a client timer.
  const notice = document.createElement("p");
  notice.textContent = t("control_legacy_unavailable");
  el.appendChild(notice);

  const modeCard = document.createElement("div");
  modeCard.className = "config-card";
  const modeTitle = document.createElement("h3");
  modeTitle.textContent = t("control_mode");
  modeCard.appendChild(modeTitle);

  const fieldset = document.createElement("fieldset");
  fieldset.className = "radio-group";
  for (const m of ["auto", "slave", "test"]) {
    const lab = document.createElement("label");
    lab.className = "radio";
    const input = document.createElement("input");
    input.type = "radio";
    input.name = "control-mode";
    input.value = m;
    input.checked = control.mode === m;
    input.disabled = true;
    const span = document.createElement("span");
    span.textContent = t("control_" + m);
    lab.appendChild(input);
    lab.appendChild(span);
    fieldset.appendChild(lab);
  }
  modeCard.appendChild(fieldset);
  el.appendChild(modeCard);

  const pumpCard = document.createElement("div");
  pumpCard.className = "config-card";
  const pumpTitle = document.createElement("h3");
  pumpTitle.textContent = t("control_pump");
  pumpCard.appendChild(pumpTitle);
  const pumpLab = document.createElement("label");
  pumpLab.className = "field";
  const pumpInput = document.createElement("button");
  pumpInput.type = "button";
  pumpInput.textContent = t("watering_stop");
  pumpInput.addEventListener("click", () => {
    postJson("/control/pump", { run: false }).then(loadControl).catch(report);
  });
  const pumpSpan = document.createElement("span");
  pumpSpan.textContent = t("control_pump_running") + ": " +
    (control.pump && typeof control.pump.running === "boolean" ? String(control.pump.running) : t("status_unavailable"));
  pumpLab.appendChild(pumpInput);
  pumpLab.appendChild(pumpSpan);
  pumpCard.appendChild(pumpLab);
  el.appendChild(pumpCard);

  const valveCard = document.createElement("div");
  valveCard.className = "config-card";
  const valveTitle = document.createElement("h3");
  valveTitle.textContent = t("control_valves");
  valveCard.appendChild(valveTitle);
  const list = document.createElement("div");
  list.className = "valve-list";
  for (const v of control.valves || []) {
    const row = document.createElement("div");
    row.className = "valve-row";
    const name = document.createElement("span");
    name.textContent = t("control_valve") + " " + v.id;
    const btn = document.createElement("button");
    btn.type = "button";
    btn.textContent = v.open === true ? t("control_close") : t("control_open");
    btn.disabled = v.open !== true;
    btn.addEventListener("click", () => {
      if (v.open !== true) return;
      postJson("/control/valves", { id: v.id, open: false })
        .then(loadControl).catch(report);
    });
    row.appendChild(name);
    row.appendChild(btn);
    list.appendChild(row);
  }
  valveCard.appendChild(list);
  el.appendChild(valveCard);

  const runCard = document.createElement("div");
  renderWateringRunState(runCard, wateringStatus);
  el.appendChild(runCard);

  const pumpSelectCard = document.createElement("div");
  renderPumpSelect(pumpSelectCard, network);
  el.appendChild(pumpSelectCard);

  const powerCard = document.createElement("div");
  renderPowerControl(powerCard);
  el.appendChild(powerCard);
}

function renderPumpSelect(el, network) {
  el.className = "config-card";
  const title = document.createElement("h3");
  title.textContent = t("control_pump_select");
  el.appendChild(title);

  const active = (network && network.pcs && network.pcs[0])
    ? network.pcs[0].active_pump : 0;
  const sel = document.createElement("select");
  sel.setAttribute("aria-label", t("control_pump_select"));
  for (const [val, label] of [[0, "auto"], [1, "main"], [2, "reserve"]]) {
    const opt = document.createElement("option");
    opt.value = val;
    opt.textContent = t("pump_" + label);
    sel.appendChild(opt);
  }
  sel.value = String(active);
  sel.disabled = true;
  el.appendChild(sel);
}

function renderPowerControl(el) {
  el.className = "config-card";
  const title = document.createElement("h3");
  title.textContent = t("control_power");
  el.appendChild(title);

  const list = document.createElement("div");
  list.className = "valve-list";
  for (const [line, label] of [["pwr1", t("control_power_pwr1")], ["pwr2", t("control_power_pwr2")]]) {
    const row = document.createElement("div");
    row.className = "valve-row";
    const name = document.createElement("span");
    name.textContent = label;
    const btn = document.createElement("button");
    btn.type = "button";
    btn.textContent = t("control_open");
    btn.disabled = true;
    row.appendChild(name);
    row.appendChild(btn);
    list.appendChild(row);
  }
  el.appendChild(list);

  const off = document.createElement("button");
  off.type = "button";
  off.className = "primary";
  off.textContent = t("control_poweroff");
  off.addEventListener("click", () => {
    postJson("/control/poweroff", {}).then(loadControl).catch(report);
  });
  el.appendChild(off);
}

function renderWateringRunState(el, status) {
  el.className = "config-card";
  const title = document.createElement("h3");
  title.textContent = t("watering_run_state");
  el.appendChild(title);

  if (!status) {
    const p = document.createElement("p");
    p.textContent = t("status_unavailable");
    el.appendChild(p);
    return;
  }

  const dl = document.createElement("dl");
  dl.className = "debug-dl";
  appendRun(dl, t("watering_active"), status.active ? t("status_ok") : t("diagnostics_idle"));
  appendRun(dl, t("watering_accounted"), (status.accounted_ul / 1000) + " ml");
  appendRun(dl, t("watering_doses"), status.doses_released);
  el.appendChild(dl);
}

function appendRun(dl, key, value) {
  const dt = document.createElement("dt");
  dt.textContent = key;
  const dd = document.createElement("dd");
  dd.textContent = value == null ? "\u2014" : String(value);
  dl.appendChild(dt);
  dl.appendChild(dd);
}
