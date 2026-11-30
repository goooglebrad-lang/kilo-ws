/* Watering section: mode/schedule/lane (global) + per-zone irrigation + manual. */

let wateringLoad = 0;
let wateringDispose = () => {};

async function loadWatering() {
  const generation = ++wateringLoad;
  wateringDispose();
  const el = document.getElementById("watering-content");
  el.innerHTML = "";
  try {
    let owner;
    try { owner = await getJson("/config/owner"); }
    catch (e) { if (e.status !== 404) throw e; }
    if (generation !== wateringLoad) return;
    if (owner && (owner.available || owner.durable)) {
      renderOwnerWatering(el, owner);
      return;
    }
    const [watering, schedule, lanes, zones] = await Promise.all([
      getJson("/config/watering"),
      getJson("/config/schedule"),
      getJson("/config/lanes"),
      getJson("/config/zones"),
    ]);
    if (generation !== wateringLoad) return;
    setState({ config: Object.assign({}, state.config, { watering, schedule, lanes, zones }) });
    renderWatering(el, { watering, schedule, lanes, zones });
  } catch (e) {
    if (generation !== wateringLoad) return;
    el.innerHTML = "";
    el.appendChild(errorText(e));
    // Safety controls must remain available even when configuration cannot load.
    renderOwnerWatering(el, null);
  }
}

const WATERING_INTENT = "watering.owner.intent.v1";
const WATERING_READINESS_TTL = 5000;
const wateringAuthorityValid = value => typeof value === "string" && /^[a-f0-9]{32}$/.test(value) && !/^0{32}$/.test(value);

// Quoted values never pass through Number, including when exporting advanced JSON.
const wateringPolicyFields = {
  zone: [
    ["id", "Zone ID (0 allocates a new stable ID)", "18446744073709551615", true],
    ["pc_serial", "Commissioned PC serial", "4294967295"],
    ["vc_serial", "Commissioned VC serial", "4294967295"],
    ["soil_serial", "Commissioned soil sensor serial", "4294967295"],
    ["outlet", "Outlet (0-3)", "3"], ["plant_count", "Plant count", "255"],
    ["network", "Network", "2", false, ["None", "Pyramid", "Trunk"]],
    ["policy", "Policy", "2", false, ["OFF", "Schedule", "Moisture"]],
    ["basis", "Dose basis", "1", false, ["Per zone", "Per plant"]],
    ["dose_ul", "Dose (uL, according to basis)", "18446744073709551615", true],
    ["volume_limit_ul", "Hard volume limit (uL)", "18446744073709551615", true],
    ["max_runtime_us", "Hard runtime limit (us)", "9223372036854775807", true],
  ],
  recurrence: [
    ["kind", "Recurrence", "4", false, ["None", "Daily", "Weekly", "Every N days", "Monthly"]],
    ["weekday_mask", "Weekday mask (Sunday=1, Monday=2, ... Saturday=64)", "127"],
    ["n_days", "Interval (days)", "65535"], ["day_of_month", "Day of month", "31"],
    ["anchor_epoch", "Anchor day (UTC epoch seconds)", "9223372036854775807", true],
    ["hour", "Hour (UTC)", "23"], ["minute", "Minute (UTC)", "59"],
    ["window_minutes", "Occurrence / moisture window (minutes)", "65535"],
  ],
  moisture: [
    ["daily_cap_ul", "Daily cap (uL)", "18446744073709551615", true],
    ["campaign_cap_ul", "Campaign cap (uL)", "18446744073709551615", true],
    ["dry_threshold_permille", "Dry threshold (permille)", "1000"],
    ["wet_threshold_permille", "Wet threshold / hysteresis (permille)", "1000"],
    ["soak_minutes", "Minimum soak (minutes)", "4294967295"],
    ["max_sample_age_us", "Maximum soil sample age (us)", "9223372036854775807", true],
    ["sensor_warmup_us", "Sensor warmup (us)", "9223372036854775807", true],
    ["max_campaign_doses", "Maximum campaign doses", "4294967295"],
  ],
};

function wateringPolicyValue(value, field) {
  const [name, , max, quoted] = field;
  if (typeof value !== "string" || !/^(0|[1-9][0-9]*)$/.test(value) || BigInt(value) > BigInt(max)) {
    throw new Error(t("watering_policy_invalid") + ": " + name);
  }
  return quoted ? value : Number(value);
}

function wateringViewMatches(view, intent) {
  return wateringAuthorityValid(intent.authority) && view.authority === intent.authority &&
    view.client_key === intent.body.idempotency_key && view.zone_id === intent.body.zone_id &&
    view.effective_revision === intent.body.expected_revision;
}

function readWateringIntent(raw = localStorage.getItem(WATERING_INTENT)) {
  if (!raw) return null;
  const intent = JSON.parse(raw);
  if (!intent.body || !/^[1-9][0-9]*$/.test(intent.body.zone_id) ||
      !/^(0|[1-9][0-9]*)$/.test(intent.body.expected_revision) ||
      !/^[a-f0-9]{32}$/.test(intent.body.idempotency_key) ||
      /^0{32}$/.test(intent.body.idempotency_key) ||
      (intent.id && !/^[1-9][0-9]*$/.test(intent.id))) throw new Error(t("watering_storage_invalid"));
  if (intent.transport_version !== 1) {
    // Older clients could mark a retry refusal definitive after a lost reply.
    intent.ambiguous = true; intent.in_flight = false; intent.rejected = false;
  } else if (typeof intent.ambiguous !== "boolean" || typeof intent.in_flight !== "boolean") {
    throw new Error(t("watering_storage_invalid"));
  } else if (intent.in_flight) {
    intent.ambiguous = true; intent.rejected = false;
  }
  return intent;
}

function wateringOperationText(view) {
  const phase = view.phase === 10 ? "terminal" : view.phase === 2 ? "queued" : "active";
  const outcomes = ["pending", "completed", "cancelled", "failed", "uncertain"];
  return t("watering_" + phase) + ": " + t("watering_" + (outcomes[view.outcome] || "uncertain")) +
    " | " + t("watering_phase") + " " + view.phase + " | " + t("watering_requested") + ": " + view.requested_ul +
    " | " + t("watering_measured") + ": " + (view.common_meter_ul == null ? t("status_unknown") : view.common_meter_ul) +
    " | " + t("watering_uncertain_volume") + ": " + (view.uncertain_ul == null ? t("status_unknown") : view.uncertain_ul);
}

function renderOwnerWatering(el, initialOwner) {
  const card = document.createElement("div");
  card.className = "config-card";
  el.appendChild(card);
  const add = (tag, text) => {
    const node = document.createElement(tag);
    if (text) node.textContent = t(text);
    card.appendChild(node);
    return node;
  };
  add("h3", "watering_run_state");
  add("p", "watering_owner_notice");
  const revision = add("p");
  const effectiveRevision = add("p");
  const armedState = add("p");
  add("p", "watering_readiness_scope");
  const readinessText = add("p");
  readinessText.setAttribute("aria-label", t("watering_readiness"));
  readinessText.setAttribute("aria-live", "polite");
  const zoneLabel = add("label", "watering_owner_zone");
  zoneLabel.className = "field";
  const zonesInput = document.createElement("select");
  zonesInput.setAttribute("aria-label", t("watering_owner_zone"));
  zoneLabel.appendChild(zonesInput);
  const operationLabel = add("label", "watering_operation_id");
  operationLabel.className = "field";
  const operationInput = document.createElement("input");
  operationInput.setAttribute("aria-label", t("watering_operation_id"));
  operationLabel.appendChild(operationInput);
  const status = add("p");
  status.setAttribute("role", "status");
  const feedback = add("p");
  feedback.setAttribute("role", "alert");
  const actions = add("div");
  actions.className = "debug-actions";
  let owner = initialOwner, zones = [], intent = null, intentRaw = null, storageFault = false;
  let provenanceBlocked = false, provenanceVerified = false;
  let disposed = false, sequence = 0, configSequence = 0, timer, busy = false;
  let readiness = null, readinessSequence = 0, readinessAt = -Infinity;
  let sourceSample = null, sourceAt = -Infinity, readinessTimer, readinessExpiry, readinessRequest;
  wateringDispose = () => {
    disposed = true; clearTimeout(timer); clearTimeout(readinessTimer); clearTimeout(readinessExpiry);
    if (readinessRequest) readinessRequest.abort();
  };
  const fail = (e) => { if (!disposed) feedback.textContent = e.message || String(e); };
  try {
    intentRaw = localStorage.getItem(WATERING_INTENT);
    intent = readWateringIntent(intentRaw);
    if (intent) {
      provenanceBlocked = !wateringAuthorityValid(intent.authority);
      operationInput.value = intent.id || "";
      status.textContent = t(provenanceBlocked ? "watering_provenance_blocked" : "watering_pending_intent");
    }
  } catch (e) { storageFault = true; fail(e); }
  const button = (key, fn) => {
    const node = document.createElement("button");
    node.type = "button";
    node.textContent = t(key);
    node.addEventListener("click", () => Promise.resolve().then(fn).catch(fail));
    actions.appendChild(node);
    return node;
  };
  const update = () => {
    const owned = !storageFault && owns(intent, intentRaw);
    start.disabled = !owned || busy || !owner || !owner.ready || !zonesInput.value || !!intent || !manualReady();
    retry.disabled = !owned || busy || provenanceBlocked || !intent || !!intent.terminal;
    newRequest.disabled = !owned || busy || provenanceBlocked || !provenanceVerified || !intent || (!intent.terminal && !intent.rejected);
    arm.disabled = busy || !owner;
    revision.textContent = t("watering_revision") + ": " + (owner ? owner.revision : t("status_unknown"));
    effectiveRevision.textContent = t("watering_policy_effective") + ": " + (owner && owner.effective_revision != null ? owner.effective_revision : t("status_unknown"));
    armedState.textContent = t("watering_policy_armed") + ": " + (readinessFresh() && readiness.selected_zone && typeof readiness.selected_zone.armed === "boolean" ?
      String(readiness.selected_zone.armed) : t("status_unknown"));
    const fresh = readinessFresh();
    const reasons = readiness ? readiness.reasons.concat(readiness.selected_zone ? readiness.selected_zone.reasons : []) : [];
    readinessText.textContent = t(!fresh ? "watering_readiness_stale" : manualReady() ?
      "watering_readiness_unknown" : "watering_readiness_inhibited") +
      (readiness ? " | observed_at_us=" + readiness.observed_at_us + " | effective_revision=" + readiness.effective_revision +
        " | eligibility_complete=" + readiness.eligibility_complete + " | admission_eligible=" + readiness.admission_eligible : "") +
      reasons.map(reason => " | " + reason.scope + ": " + reason.code + (reason.impact ? " [" + reason.impact + "]" : "")).join("");
  };
  const readinessFresh = () => readiness && owner && readiness.effective_revision === owner.revision &&
    (readiness.selected_zone ? readiness.selected_zone.zone_id : "") === zonesInput.value &&
    performance.now() >= readinessAt && performance.now() - readinessAt < WATERING_READINESS_TTL;
  const manualReady = () => {
    if (!readinessFresh()) return false;
    const reasons = readiness.reasons.concat(readiness.selected_zone ? readiness.selected_zone.reasons : []);
    // Calendar/trigger clock validity is not a manual monotonic-admission gate.
    return !reasons.some(reason => reason.code !== "clock_invalid" && reason.impact !== "trigger_only");
  };
  const refreshReadiness = async () => {
    const seq = ++readinessSequence, selected = zonesInput.value, expectedRevision = owner && owner.revision;
    clearTimeout(readinessTimer); clearTimeout(readinessExpiry);
    if (readinessRequest) readinessRequest.abort();
    const request = new AbortController();
    readinessRequest = request;
    const acquiredAt = performance.now();
    const deadline = setTimeout(() => request.abort(), 3000);
    // Keep the previous diagnostics visible, but do not permit a new dose while sampling.
    readinessAt = -Infinity; update();
    try {
      const snapshot = await apiResult(await fetch(API + "/control/readiness" +
        (selected ? "?zone_id=" + encodeURIComponent(selected) : ""), { signal: request.signal }));
      if (disposed || seq !== readinessSequence || zonesInput.value !== selected || !owner || owner.revision !== expectedRevision) return;
      const zone = snapshot.selected_zone;
      const validReasons = list => Array.isArray(list) && list.every(reason => reason &&
        typeof reason.code === "string" && (reason.scope === "global" || reason.scope === "zone"));
      if (snapshot.readable !== true || snapshot.effective_revision !== expectedRevision ||
          typeof snapshot.observed_at_us !== "string" || !/^(0|[1-9][0-9]*)$/.test(snapshot.observed_at_us) ||
          (selected ? !zone || zone.zone_id !== selected || !validReasons(zone.reasons) : zone !== null) ||
          !validReasons(snapshot.reasons)) throw new Error(t("watering_readiness_stale"));
      const sample = BigInt(snapshot.observed_at_us);
      if (sourceSample !== null && sample < sourceSample) throw new Error(t("watering_readiness_stale"));
      if (sample !== sourceSample) { sourceSample = sample; sourceAt = acquiredAt; }
      readiness = snapshot;
      // Arrival time must not rejuvenate a delayed or repeatedly returned old sample.
      readinessAt = Math.min(acquiredAt, sourceAt);
      readinessExpiry = setTimeout(() => { if (!disposed && seq === readinessSequence) update(); },
        Math.max(0, WATERING_READINESS_TTL - (performance.now() - readinessAt)));
    } catch (e) {
      if (disposed || seq !== readinessSequence) return;
      readinessAt = -Infinity;
    } finally {
      clearTimeout(deadline);
      if (!disposed && seq === readinessSequence) {
        readinessRequest = null; update();
        readinessTimer = setTimeout(refreshReadiness, 2000);
      }
    }
  };
  // Compare the entire stored snapshot, not only the key: newer terminal metadata
  // also belongs to the newer renderer. Check and write have no intervening await.
  const owns = (expected, raw) => !disposed && intent === expected && intentRaw === raw &&
    localStorage.getItem(WATERING_INTENT) === raw;
  const current = (seq, expected, raw) => seq === sequence && owns(expected, raw);
  const persist = (next, expected, raw) => {
    if (!owns(expected, raw)) throw new Error(t("watering_intent_changed"));
    const nextRaw = JSON.stringify(next);
    localStorage.setItem(WATERING_INTENT, nextRaw);
    intent = next; intentRaw = nextRaw;
  };
  const blockProvenance = () => {
    provenanceBlocked = true; provenanceVerified = false;
    status.textContent = t("watering_provenance_blocked");
    update();
  };
  const authority = async () => {
    const result = await getJson("/operations/authority");
    if (!wateringAuthorityValid(result.identity)) throw new Error(t("watering_provenance_blocked"));
    return result.identity;
  };
  const show = (view, expected, raw, seq) => {
    if (!current(seq, expected, raw)) return false;
    if (String(view.id) !== operationInput.value) return;
    if (expected) {
      if ((expected.id && expected.id !== view.id) || !wateringViewMatches(view, expected)) { blockProvenance(); return false; }
      if (expected.terminal && view.phase !== 10) return false;
      persist({ ...expected, id: view.id, terminal: view.phase === 10, rejected: false,
        transport_version: 1, ambiguous: false, in_flight: false }, expected, raw);
      provenanceVerified = true; provenanceBlocked = false;
    }
    status.textContent = wateringOperationText(view);
    update();
    return true;
  };
  const poll = async () => {
    clearTimeout(timer);
    const id = operationInput.value;
    if (!/^[1-9][0-9]*$/.test(id)) throw new Error(t("watering_operation_required"));
    const seq = ++sequence;
    const expected = intent, raw = intentRaw;
    let view;
    try { view = await getJson("/operations?id=" + encodeURIComponent(id)); }
    catch (e) {
      if (!current(seq, expected, raw)) return;
      if (current(seq, expected, raw) && operationInput.value === id) {
        if (expected) { provenanceVerified = false; provenanceBlocked = true; update(); }
        status.textContent = t("watering_observation_failed");
      }
      throw e;
    }
    if (!current(seq, expected, raw) || operationInput.value !== id) return;
    if (!show(view, expected, raw, seq)) return;
    if (view.phase !== 10) timer = setTimeout(() => poll().catch(fail), 1500);
  };
  const send = async (checkedAuthority, firstSend = false) => {
    if (busy || !intent || provenanceBlocked || !wateringAuthorityValid(intent.authority)) return;
    if (firstSend && !manualReady()) return;
    busy = true; update();
    const seq = ++sequence;
    let expected = intent, raw = intentRaw, posted = false;
    const previouslyAmbiguous = expected.ambiguous !== false || expected.in_flight === true;
    try {
      const identity = checkedAuthority || await authority();
      if (!current(seq, expected, raw)) return;
      if (identity !== expected.authority) { blockProvenance(); return; }
      provenanceVerified = true;
      if (firstSend && !manualReady()) return;
      // Persist before dispatch so reload during flight cannot imply non-admission.
      persist({ ...expected, rejected: false, transport_version: 1,
        ambiguous: previouslyAmbiguous, in_flight: true }, expected, raw);
      expected = intent; raw = intentRaw;
      posted = true;
      const view = await postJson("/operations/start", expected.body);
      if (!current(seq, expected, raw)) return;
      if (!view || !/^[1-9][0-9]*$/.test(view.id) || !wateringViewMatches(view, expected) ||
          (expected.id && expected.id !== view.id)) {
        blockProvenance(); return;
      }
      persist({ ...expected, id: view.id, terminal: view.phase === 10,
        ambiguous: false, in_flight: false }, expected, raw);
      operationInput.value = view.id;
      feedback.textContent = "";
      status.textContent = wateringOperationText(view);
      if (!intent.terminal) await poll().catch(fail);
    } catch (e) {
      if (!current(seq, expected, raw)) return;
      if (!posted) blockProvenance();
      if (posted) {
        const refusals = ["invalid_request", "invalid_state", "expired", "outside_window", "suspended",
          "budget_profile_unavailable", "water_inventory_unknown", "insufficient_water", "rolling_cap_exceeded", "minimum_interval_pending"];
        const definite = !previouslyAmbiguous && !expected.id && (e.status === 400 || e.status === 409) &&
          e.body && e.body.layer !== "transport" && typeof e.body.ready === "boolean" &&
          typeof e.body.durable === "boolean" && refusals.includes(e.body.error);
        persist({ ...expected, rejected: !!definite, ambiguous: !definite, in_flight: false }, expected, raw);
      }
      fail(new Error(t("watering_pending_intent") + " " + e.message));
    } finally { busy = false; if (!disposed) update(); }
  };
  const start = button("watering_start", async () => {
    if (intent || busy || storageFault || !owner || !manualReady() || !zones.some(z => z.id === zonesInput.value)) return;
    const seq = ++sequence;
    const expected = intent, raw = intentRaw;
    const zone = zonesInput.value, revision = owner.revision;
    busy = true; update();
    let identity;
    try {
      identity = await authority();
      if (!current(seq, expected, raw)) return;
      if (!manualReady() || zonesInput.value !== zone || owner.revision !== revision) throw new Error(t("watering_readiness_stale"));
      const bytes = crypto.getRandomValues(new Uint8Array(16));
      const key = Array.from(bytes, b => b.toString(16).padStart(2, "0")).join("");
      persist({ authority: identity, transport_version: 1, ambiguous: false, in_flight: false,
        body: { zone_id: zone, expected_revision: revision, idempotency_key: key } }, expected, raw);
      provenanceVerified = true; provenanceBlocked = false;
    } catch (e) {
      if (!current(seq, expected, raw)) return;
      throw e;
    } finally { busy = false; if (!disposed) update(); }
    if (!disposed && intent && intent.authority === identity) await send(identity, true);
  });
  const retry = button("watering_retry", () => send());
  const newRequest = button("watering_new_request", async () => {
    if (!intent || provenanceBlocked || !provenanceVerified || (!intent.terminal && !intent.rejected) || busy) return;
    const expected = intent, raw = intentRaw, seq = ++sequence;
    let identity;
    try { identity = await authority(); }
    catch (e) { if (!current(seq, expected, raw)) return; blockProvenance(); throw e; }
    if (!current(seq, expected, raw)) return;
    if (identity !== expected.authority) { blockProvenance(); return; }
    localStorage.removeItem(WATERING_INTENT);
    intent = null; intentRaw = null; provenanceVerified = false; update();
  });
  const arm = button("watering_arm", async () => {
    const seq = sequence, expected = intent, raw = intentRaw;
    const result = await postJson("/control/arm", { expected_revision: owner.revision });
    if (!current(seq, expected, raw)) return;
    feedback.textContent = t("watering_arm_ack") + " " + result.effective_revision;
    await refreshReadiness();
  });
  button("watering_stop", async () => {
    const id = operationInput.value;
    if (!/^[1-9][0-9]*$/.test(id)) throw new Error(t("watering_operation_required"));
    const seq = ++sequence, expected = intent, raw = intentRaw;
    if (expected || storageFault) {
      if (storageFault || provenanceBlocked || !wateringAuthorityValid(expected.authority) || expected.id !== id) {
        throw new Error(t("watering_provenance_blocked"));
      }
      try {
        const identity = await authority();
        if (!current(seq, expected, raw)) return;
        if (identity !== expected.authority) { blockProvenance(); return; }
        const view = await getJson("/operations?id=" + encodeURIComponent(id));
        if (!current(seq, expected, raw) || operationInput.value !== id) return;
        if (view.id !== id || !wateringViewMatches(view, expected)) { blockProvenance(); return; }
      } catch (e) { if (!current(seq, expected, raw)) return; blockProvenance(); throw e; }
    }
    if (!current(seq, expected, raw)) return;
    try { await postJson("/operations/stop", { id }); }
    catch (e) { if (current(seq, expected, raw)) throw e; return; }
    if (!current(seq, expected, raw)) return;
    feedback.textContent = t("watering_stop_pending");
    await poll();
  });
  button("watering_abort", async () => {
    const seq = ++sequence, expected = intent, raw = intentRaw;
    try { await postJson("/operations/abort", {}); }
    catch (e) { if (current(seq, expected, raw)) throw e; return; }
    if (!current(seq, expected, raw)) return;
    feedback.textContent = t("watering_abort_pending");
    if (/^[1-9][0-9]*$/.test(operationInput.value)) await poll();
  });
  button("watering_refresh_operation", poll);
  operationInput.addEventListener("input", () => { ++sequence; clearTimeout(timer); status.textContent = ""; });
  const refresh = async () => {
    const seq = ++configSequence;
    const nextOwner = await getJson("/config/owner");
    const nextZones = [];
    let offset = 0;
    do {
      const page = await getJson("/config/owner/zones?offset=" + offset + "&expected_revision=" + nextOwner.revision);
      if (page.revision !== nextOwner.revision) throw new Error(t("watering_stale"));
      nextZones.push(...page.zones);
      offset = page.next_offset;
    } while (offset !== null);
    if (disposed || seq !== configSequence) return;
    owner = nextOwner; zones = nextZones;
    const selected = zonesInput.value;
    zonesInput.innerHTML = "";
    const empty = document.createElement("option");
    empty.value = ""; empty.textContent = t("watering_select_zone"); zonesInput.appendChild(empty);
    zones.forEach(z => {
      const option = document.createElement("option");
      option.value = z.id; option.textContent = "Zone " + z.id + " / VC " + z.vc_serial;
      zonesInput.appendChild(option);
    });
    zonesInput.value = zones.some(z => z.id === selected) ? selected : "";
    invalidatePreview();
    update();
    await refreshReadiness();
  };
  button("watering_refresh_config", refresh);
  zonesInput.addEventListener("change", () => { invalidatePreview(); refreshReadiness(); });
  const editor = add("details");
  editor.open = true;
  const summary = document.createElement("summary");
  summary.textContent = t("watering_policy_editor"); editor.appendChild(summary);
  const draftStatus = document.createElement("p"); editor.appendChild(draftStatus);
  const notice = document.createElement("p"); notice.textContent = t("watering_policy_notice"); editor.appendChild(notice);
  const controls = {}, groups = {};
  let editRevision, originalZone, editGeneration = 0, saving = false;
  const changed = () => { ++editGeneration; draftStatus.textContent = t("watering_policy_draft") + ": " + editRevision; visibility(); };
  for (const [group, fields] of Object.entries(wateringPolicyFields)) {
    const fieldset = document.createElement("fieldset"); groups[group] = fieldset; editor.appendChild(fieldset);
    const legend = document.createElement("legend"); legend.textContent = t("watering_policy_" + group); fieldset.appendChild(legend);
    for (const field of fields) {
      const [name, label, , , choices] = field;
      const wrapper = document.createElement("label"); wrapper.className = "field";
      const caption = document.createElement("span");
      caption.textContent = t("watering_policy_field_" + name); wrapper.appendChild(caption);
      const input = document.createElement(choices ? "select" : "input");
      input.setAttribute("aria-label", t("watering_policy_field_" + name));
      if (choices) choices.forEach((text, i) => {
        const option = document.createElement("option"); option.value = String(i);
        option.textContent = t("watering_policy_choice_" + name + "_" + i); input.appendChild(option);
      });
      else { input.type = "text"; input.inputMode = "numeric"; }
      input.value = "0"; input.disabled = true;
      input.addEventListener(choices ? "change" : "input", changed);
      wrapper.appendChild(input); fieldset.appendChild(wrapper); controls[group + "." + name] = input;
    }
  }
  const visibility = () => {
    const policy = controls["zone.policy"].value;
    groups.recurrence.hidden = policy === "0";
    groups.moisture.hidden = policy !== "2";
    for (const name of ["dose_ul", "volume_limit_ul", "max_runtime_us"]) {
      controls["zone." + name].disabled = editRevision === undefined || policy === "0";
    }
    for (const [name, kind] of [["weekday_mask", "2"], ["n_days", "3"], ["anchor_epoch", "3"], ["day_of_month", "4"]]) {
      controls["recurrence." + name].disabled = editRevision === undefined || controls["recurrence.kind"].value !== kind;
    }
  };
  const loadDraft = zone => {
    for (const [group, fields] of Object.entries(wateringPolicyFields)) for (const field of fields) {
      const source = group === "zone" ? zone : zone[group];
      if (!source || !Object.hasOwn(source, field[0])) continue;
      const value = source[field[0]];
      if (field[3] ? typeof value !== "string" : typeof value !== "number" || !Number.isSafeInteger(value)) {
        throw new Error(t("watering_policy_invalid") + ": " + field[0]);
      }
      wateringPolicyValue(String(value), field);
    }
    originalZone = JSON.parse(JSON.stringify(zone));
    if (originalZone.moisture) delete originalZone.moisture.dose_ul;
    for (const [group, fields] of Object.entries(wateringPolicyFields)) for (const field of fields) {
      const input = controls[group + "." + field[0]], source = group === "zone" ? originalZone : originalZone[group] || {};
      input.value = String(source[field[0]] ?? "0"); input.disabled = false;
    }
    // Persisted IDs cannot be changed into a different zone or a new allocation.
    controls["zone.id"].readOnly = true;
    ++editGeneration; draftStatus.textContent = t("watering_policy_loaded") + ": " + editRevision;
    json.value = JSON.stringify(originalZone, null, 2); visibility();
  };
  const readDraft = () => {
    if (editRevision === undefined) throw new Error(t("watering_edit_selected"));
    const zone = JSON.parse(JSON.stringify(originalZone));
    for (const [group, fields] of Object.entries(wateringPolicyFields)) {
      const required = group === "zone" || (group === "recurrence" && controls["zone.policy"].value !== "0") ||
        (group === "moisture" && controls["zone.policy"].value === "2");
      const target = group === "zone" ? zone : zone[group] || (required ? (zone[group] = {}) : null);
      if (!target) continue;
      for (const field of fields) {
        const input = controls[group + "." + field[0]];
        if (!required && !Object.hasOwn(target, field[0])) continue;
        if (group === "zone" && !Object.hasOwn(target, field[0]) && input.disabled) continue;
        target[field[0]] = wateringPolicyValue(input.value, field);
      }
    }
    if (zone.id !== originalZone.id) throw new Error(t("watering_policy_invalid") + ": id");
    if (zone.policy === 2 && zone.moisture.wet_threshold_permille <= zone.moisture.dry_threshold_permille) {
      throw new Error(t("watering_policy_hysteresis"));
    }
    return zone;
  };
  const advanced = document.createElement("details"); editor.appendChild(advanced);
  const advancedSummary = document.createElement("summary"); advancedSummary.textContent = t("watering_policy_advanced"); advanced.appendChild(advancedSummary);
  const json = document.createElement("textarea");
  json.rows = 14; json.style.width = "100%";
  json.setAttribute("aria-label", t("watering_zone_editor")); advanced.appendChild(json);
  const editButton = (key, fn, parent = editor) => {
    const b = document.createElement("button"); b.type = "button"; b.textContent = t(key);
    b.addEventListener("click", () => Promise.resolve().then(fn).catch(fail)); parent.appendChild(b);
    return b;
  };
  editButton("watering_policy_export", () => { json.value = JSON.stringify(readDraft(), null, 2); }, advanced);
  editButton("watering_policy_import", () => {
    if (editRevision === undefined) throw new Error(t("watering_edit_selected"));
    const imported = JSON.parse(json.value);
    if (imported.id !== originalZone.id) throw new Error(t("watering_policy_invalid") + ": id");
    loadDraft(imported); changed();
  }, advanced);
  editButton("watering_edit_selected", () => {
    if (saving) return;
    const zone = zones.find(z => z.id === zonesInput.value);
    if (!zone) throw new Error(t("watering_select_zone"));
    editRevision = owner.revision; loadDraft(zone);
  });
  editButton("watering_new_zone", () => {
    if (saving) return;
    if (!owner) throw new Error(t("watering_stale"));
    editRevision = owner.revision;
    loadDraft({ id: "0", pc_serial: 1, vc_serial: 1, soil_serial: 1,
      outlet: 0, plant_count: 1, network: 2, policy: 0, basis: 0 });
  });
  const save = editButton("watering_save_zone", async () => {
    if (saving) return;
    const zone = readDraft(), generation = editGeneration;
    saving = true; save.disabled = true;
    try {
      const result = await postJson("/config/owner/zones", { expected_revision: editRevision, zone });
      if (disposed) return;
      feedback.textContent = t("watering_zone_saved");
      if (result && typeof result.id === "string" && typeof result.committed_revision === "string" && generation === editGeneration) {
        editRevision = result.committed_revision; loadDraft({ ...zone, id: result.id });
      }
      await refresh();
    } catch (e) {
      if (!disposed) { draftStatus.textContent = t("watering_policy_preserved") + ": " + editRevision; throw e; }
    } finally { saving = false; if (!disposed) save.disabled = false; }
  });
  const preview = add("p"); preview.setAttribute("aria-label", t("watering_policy_preview")); preview.setAttribute("aria-live", "polite");
  let previewGeneration = 0;
  function invalidatePreview() { ++previewGeneration; preview.textContent = t("watering_policy_preview_notice"); }
  button("watering_policy_preview", async () => {
    const selected = zonesInput.value, savedRevision = owner && owner.revision, seq = ++previewGeneration;
    preview.textContent = t("watering_policy_preview_notice");
    if (!selected || !savedRevision) return;
    try {
      const result = await getJson("/config/owner/preview?zone_id=" + encodeURIComponent(selected) + "&expected_revision=" + savedRevision);
      if (disposed || seq !== previewGeneration || zonesInput.value !== selected || owner.revision !== savedRevision) return;
      const epoch = value => value === null || typeof value === "string" && /^(0|[1-9][0-9]*)$/.test(value) && BigInt(value) <= 9223372036854775807n;
      if (result.zone_id !== selected || result.revision !== savedRevision || result.effective_revision !== savedRevision ||
          result.permission !== false || result.eligibility_only !== true || ![0, 1, 2].includes(result.policy) ||
          !["occurrence_available", "invalid_clock", "off", "moisture_no_scheduled_dose", "pending_scan", "no_occurrence"].includes(result.reason) ||
          !epoch(result.occurrence_utc_epoch_s) || !epoch(result.window_close_utc_epoch_s) ||
          (result.occurrence_utc_epoch_s === null) !== (result.window_close_utc_epoch_s === null) ||
          (result.reason !== "occurrence_available" && result.occurrence_utc_epoch_s !== null)) throw new Error(t("watering_stale"));
      preview.textContent = t("watering_policy_preview_notice") + " | " + t("watering_revision") + ": " + savedRevision +
        " | " + t("watering_policy_preview_" + result.reason) +
        (result.occurrence_utc_epoch_s === null ? "" : " | " + t("watering_policy_next") + ": " + result.occurrence_utc_epoch_s +
          " | " + t("watering_policy_close") + ": " + result.window_close_utc_epoch_s);
    } catch (e) {
      if (!disposed && seq === previewGeneration) preview.textContent = t("watering_policy_preview_unavailable") + ": " + e.message;
    }
  });
  visibility(); invalidatePreview();
  update();
  refreshReadiness();
  refresh().catch(fail);
  if (intent && intent.id) poll().catch(fail);
}

function renderWatering(el, cfg) {
  el.innerHTML = "";

  const manualCard = document.createElement("div");
  renderManualWatering(manualCard);
  el.appendChild(manualCard);

  const modeCard = document.createElement("div");
  renderWateringMode(modeCard, cfg.watering, saveWatering);
  el.appendChild(modeCard);

  const scheduleCard = document.createElement("div");
  renderSchedule(scheduleCard, cfg.schedule, saveSchedule);
  el.appendChild(scheduleCard);

  const zonesCard = document.createElement("div");
  renderZoneConfig(zonesCard, cfg.zones, saveZone, editZone);
  el.appendChild(zonesCard);

  const lanesCard = document.createElement("div");
  renderLaneControl(lanesCard, cfg.lanes.lanes || [], saveLane);
  el.appendChild(lanesCard);
}

function renderManualWatering(el) {
  el.innerHTML = "";
  const card = document.createElement("div");
  card.className = "config-card";

  const head = document.createElement("div");
  head.className = "card-head";
  const title = document.createElement("h3");
  title.textContent = t("watering_run_state");
  head.appendChild(title);
  card.appendChild(head);

  const target = document.createElement("label");
  target.className = "field";
  const span = document.createElement("span");
  span.textContent = t("watering_target");
  const input = document.createElement("input");
  input.type = "text";
  input.placeholder = "VC-0001";
  target.appendChild(span);
  target.appendChild(input);
  card.appendChild(target);

  const actions = document.createElement("div");
  actions.className = "debug-actions";
  for (const op of ["start", "stop", "abort"]) {
    const btn = document.createElement("button");
    btn.type = "button";
    btn.textContent = t("watering_" + op);
    btn.addEventListener("click", () => {
      const body = {};
      if (op === "start" && input.value) {
        body.vc_serial = input.value;
      } else if (input.value) {
        body.vc_serial = input.value;
      }
      postJson("/watering/" + op, body).then(() => {
        report({ message: t("watering_" + op) + " ok" });
      }).catch(report);
    });
    actions.appendChild(btn);
  }
  card.appendChild(actions);

  el.appendChild(card);
}

async function saveWatering(patch) {
  try {
    await postJson("/config/watering", patch);
    await loadWatering();
  } catch (e) {
    report(e);
  }
}

async function saveSchedule(patch) {
  try {
    await postJson("/config/schedule", patch);
    await loadWatering();
  } catch (e) {
    report(e);
  }
}

async function saveLane(patch) {
  try {
    await postJson("/config/lanes", patch);
    await loadWatering();
  } catch (e) {
    report(e);
  }
}

async function saveZone(patch) {
  try {
    await postJson("/config/zones", patch);
    await loadWatering();
  } catch (e) {
    report(e);
  }
}

async function editZone(op, body) {
  const paths = {
    add: "/config/zones/add",
    remove: "/config/zones/remove",
    replace: "/config/zones/vc/replace",
    reassign: "/config/zones/vc/reassign",
  };
  try {
    await postJson(paths[op], body);
    await loadWatering();
  } catch (e) {
    report(e);
  }
}
