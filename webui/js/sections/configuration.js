/* Configuration section: network, per-VC config, zones, controller settings. */

const configFormat = (key, values) => t(key).replace(/\{(\w+)\}/g,
  (_, name) => String(values[name] ?? ""));

let setupChecksContext = null;
let configurationVisit = 0;
let configurationInteraction = 0;
const configurationSaveOutcome = { vc: null, settings: null };
let configurationSettingsServerFenced = false;
let configurationSettingsFenceGeneration = 0;
let configurationSettingsReadSequence = 0;
const configurationStalePolicy = {};
const configurationLegacyPolicyCards = new WeakSet();
const configurationPolicyRefreshNotices = new WeakSet();
const configurationSetupViews = new WeakMap();
let configurationSaveNotices = {};
let configurationReturnPending = null;
let configurationTimeExpiry = null;
let configurationTimeSuspended = false;
let configurationTimeRequestFence = null;
let configurationPageSuspended = document.hidden === true;
const configurationBudget = { generation: 0, controller: null, timer: null, value: null,
  started: null, active: false, initial: false, card: null };

function configurationBudgetCurrent() {
  const b = configurationBudget, age = performance.now() - b.started;
  return b.active && !document.hidden && state.connected === true &&
    (typeof currentRoute !== "function" || currentRoute() === "configuration") &&
    typeof b.started === "number" && Number.isFinite(age) && age >= 0 && age < STATUS_MAX_AGE_MS &&
    validBudgetProjection(b.value) ? b.value : null;
}

function clearConfigurationBudget() {
  const b = configurationBudget;
  ++b.generation;
  if (b.controller) b.controller.abort();
  b.controller = null;
  clearTimeout(b.timer);
  b.timer = null;
  b.value = null;
  b.started = null;
  updateSetupTank();
}

function configurationBudgetCanRead() {
  return configurationBudget.active && !configurationBudget.controller && !document.hidden &&
    state.connected === true && snapshotFresh() &&
    (typeof currentRoute !== "function" || currentRoute() === "configuration");
}

async function loadConfigurationBudget() {
  const b = configurationBudget;
  if (!configurationBudgetCanRead()) return;
  b.initial = false;
  clearConfigurationBudget();
  const generation = ++b.generation, started = performance.now(), controller = new AbortController();
  b.controller = controller;
  const current = () => generation === b.generation && !controller.signal.aborted && b.active &&
    !document.hidden && state.connected === true && snapshotFresh() &&
    (typeof currentRoute !== "function" || currentRoute() === "configuration");
  updateSetupTank();
  b.timer = setTimeout(() => { if (generation === b.generation) clearConfigurationBudget(); }, STATUS_MAX_AGE_MS);
  try {
    const data = await getJson("/budget", { signal: controller.signal });
    if (!current()) { if (generation === b.generation) clearConfigurationBudget(); return; }
    const age = performance.now() - started;
    if (!Number.isFinite(started) || !Number.isFinite(age) || age < 0 || age >= STATUS_MAX_AGE_MS ||
        !validBudgetProjection(data)) { clearConfigurationBudget(); return; }
    b.controller = null;
    b.value = data;
    b.started = started;
    updateSetupTank();
  } catch (e) {
    if (generation === b.generation) clearConfigurationBudget();
  }
}

function configurationBudgetConnectionChanged() {
  const b = configurationBudget;
  if (!b.active) return;
  if (document.hidden || !state.connected ||
      (typeof currentRoute === "function" && currentRoute() !== "configuration")) {
    if (b.controller || b.value) { b.initial = false; clearConfigurationBudget(); }
    updateSetupTank();
  } else if (b.initial && configurationBudgetCanRead()) loadConfigurationBudget();
  else updateSetupTank();
}

function suspendConfigurationBudget() {
  configurationPageSuspended = true;
  if (!configurationBudget.active) return;
  configurationTimeSuspended = true;
  configurationBudget.initial = false;
  clearConfigurationBudget();
  clearTimeout(configurationTimeExpiry);
  configurationTimeExpiry = null;
}
function resumeConfigurationTime() {
  if (!configurationPageSuspended) return;
  configurationPageSuspended = false;
  configurationTimeRequestFence = statusRequestSequence;
  if (!configurationBudget.active ||
      (typeof currentRoute === "function" && currentRoute() !== "configuration")) return;
  configurationTimeSuspended = false;
  updateSetupTank();
  if (typeof refreshStatusClock === "function") refreshStatusClock();
}
try {
  for (const key of Object.keys(configurationSaveOutcome)) {
    const marker = sessionStorage.getItem("config-save-uncertain-" + key);
    if (marker === "topology" && key === "vc") configurationSaveOutcome[key] = "topology";
    else if (marker !== null && marker !== "done") configurationSaveOutcome[key] = "uncertain";
  }
} catch (e) {
  for (const key of Object.keys(configurationSaveOutcome)) {
    if (!configurationSaveOutcome[key]) configurationSaveOutcome[key] = "storage";
  }
}
if (typeof document.addEventListener === "function") {
  // History restoration and layout can emit scroll events without user input.
  for (const type of ["pointerdown", "pointermove", "touchstart", "click", "contextmenu", "wheel", "keydown", "keyup", "input", "change", "focusin"]) {
    document.addEventListener(type, () => { configurationInteraction++; }, true);
  }
}
function discardConfigurationVisit() {
  ++configurationVisit;
  configurationReturnPending = null;
  leaveConfiguration();
  document.getElementById("configuration-content").innerHTML = "";
}

async function loadConfiguration() {
  clearConfigurationBudget();
  clearTimeout(configurationTimeExpiry);
  configurationTimeExpiry = null;
  configurationBudget.active = true;
  configurationTimeSuspended = document.hidden || configurationPageSuspended;
  configurationBudget.initial = true;
  configurationBudget.card = null;
  const visit = ++configurationVisit;
  configurationReturnPending = null;
  const current = () => visit === configurationVisit && (typeof location === "undefined" || location.hash === "#configuration" ||
    (typeof restoringSetupHistory !== "undefined" && restoringSetupHistory && setupChecksContext &&
      ["configuration", "returning"].includes(setupChecksContext.stage)));
  const focusBeforeLoad = document.activeElement;
  const interactionBeforeLoad = configurationInteraction;
  const el = document.getElementById("configuration-content");
  el.innerHTML = "";
  configurationSaveNotices = {};
  const provisioningCard = document.createElement("div");
  const networkCard = document.createElement("div");
  const policyCard = document.createElement("div");
  const reArmCard = document.createElement("div");
  const checklistCard = document.createElement("div");
  const importCard = document.createElement("div");
  const resetCard = document.createElement("div");
  el.appendChild(provisioningCard);
  el.appendChild(networkCard);
  el.appendChild(policyCard);
  el.appendChild(reArmCard);
  el.appendChild(checklistCard);
  el.appendChild(importCard);
  el.appendChild(resetCard);
  for (const key of Object.keys(configurationSaveOutcome)) {
    if (configurationSaveOutcome[key]) configurationSaveNotice(key, configurationSaveOutcome[key]);
  }
  // Independent cards stay usable even when another service is unavailable.
  const [provisioning, network, policy] = await Promise.all([
    loadConfigurationCard(provisioningCard, "/config/network", "provisioning", renderProvisioning, current),
    loadConfigurationCard(networkCard, "/network", "network", renderNetwork, current),
    loadConfigurationPolicy(policyCard, current),
    loadReArmReview(reArmCard, current),
  ]);
  if (!current()) return;
  renderSetupChecklist(checklistCard, provisioning, network, policy === configurationStalePolicy ? null : policy);
  configurationBudget.card = checklistCard;
  configurationBudgetConnectionChanged();
  renderImportReview(importCard);
  renderIrrigationReset(resetCard, () => {
    if (current()) loadConfigurationPolicy(policyCard, current, policyCurrent => {
      if (!policyCurrent()) return;
      setState({ config: Object.assign({}, state.config, {
        zones: null, vcConfig: null, settings: null, owner: null, ownerZones: null,
      }) });
      if (policyCurrent()) invalidateSetupPolicy(checklistCard);
    });
  });
  configurationReturnPending = { visit, el, checklistCard, focusBeforeLoad, interactionBeforeLoad };
  finishConfigurationReturn();
}

function finishConfigurationReturn() {
  const pending = configurationReturnPending;
  if (!pending || pending.visit !== configurationVisit || !setupChecksContext || setupChecksContext.stage !== "returning" ||
      location.hash !== "#configuration" || !pending.el.contains(pending.checklistCard) ||
      setupChecksContext.url !== location.pathname + location.search) return;
  configurationReturnPending = null;
  const row = setupChecksContext.row;
  setupChecksContext.stage = "configuration";
  const target = document.querySelector('#config-setup-' + row + ' a');
  if (target && document.activeElement === pending.focusBeforeLoad && configurationInteraction === pending.interactionBeforeLoad) target.focus();
}

function configurationAfterHistoryRestore() {
  for (const key of Object.keys(configurationSaveOutcome)) {
    if (configurationSaveOutcome[key]) configurationSaveNotice(key, configurationSaveOutcome[key]);
  }
  finishConfigurationReturn();
}

/* WUI-19 paste review plus a two-step reviewed commit. Validation is read-only;
 * only an explicit confirmation of a valid review can POST import/apply. */
const configurationImport = {
  generation: 0,
  disposers: [],
  isImportBusy: () => false,
  resetBusy: false,
  onImportRender: null,
  renderImport: null,
};
function leaveConfiguration() {
  configurationBudget.active = false;
  configurationTimeSuspended = true;
  configurationBudget.initial = false;
  clearConfigurationBudget();
  clearTimeout(configurationTimeExpiry);
  configurationTimeExpiry = null;
  configurationBudget.card = null;
  disposeConfigurationImport();
}
function disposeConfigurationImport() {
  configurationImport.generation++;
  configurationImport.isImportBusy = () => false;
  configurationImport.resetBusy = false;
  configurationImport.onImportRender = null;
  configurationImport.renderImport = null;
  const disposers = configurationImport.disposers;
  configurationImport.disposers = [];
  for (const dispose of disposers) {
    try { dispose(); } catch (e) { /* ignore */ }
  }
}
if (typeof window !== "undefined" && typeof window.addEventListener === "function") {
  window.addEventListener("hashchange", () => {
    if ((typeof restoringSetupHistory !== "undefined" && restoringSetupHistory) ||
        (typeof setupHistorySkipHash !== "undefined" && setupHistorySkipHash > 0)) return;
    if (typeof currentRoute === "function" && currentRoute() !== "configuration") {
      leaveConfiguration();
    }
  });
}

function renderImportReview(el) {
  disposeConfigurationImport();
  const generation = configurationImport.generation;
  const BODY_LIMIT = 32768;
  const decimal = value => typeof value === "string" && /^(0|[1-9][0-9]{0,19})$/.test(value)
    && BigInt(value) <= 18446744073709551615n;
  const utf8Bytes = text => {
    let bytes = 0;
    for (let i = 0; i < text.length; i++) {
      const code = text.charCodeAt(i);
      if (code < 0x80) bytes += 1;
      else if (code < 0x800) bytes += 2;
      else if (code >= 0xd800 && code <= 0xdbff && i + 1 < text.length) {
        const next = text.charCodeAt(i + 1);
        if (next >= 0xdc00 && next <= 0xdfff) { bytes += 4; i++; }
        else bytes += 3;
      } else bytes += 3;
    }
    return bytes;
  };
  const identityText = value => {
    if (value === "digest_match") return t("config_import_identity_digest_match");
    if (value === "mismatch") return t("config_import_identity_mismatch");
    if (value === "not_checked") return t("config_import_identity_not_checked");
    return t("config_import_identity_unknown");
  };
  const readDiff = diff => {
    if (!diff || typeof diff !== "object") return null;
    const added = diff.added, removed = diff.removed, changed = diff.changed;
    if (!Number.isInteger(diff.added_count) || diff.added_count < 0 || diff.added_count > 36
        || !Number.isInteger(diff.removed_count) || diff.removed_count < 0 || diff.removed_count > 36
        || !Number.isInteger(diff.changed_count) || diff.changed_count < 0 || diff.changed_count > 36
        || !Array.isArray(added) || added.length !== diff.added_count
        || !Array.isArray(removed) || removed.length !== diff.removed_count
        || !Array.isArray(changed) || changed.length !== diff.changed_count
        || !added.every(decimal) || !removed.every(decimal)
        || !changed.every(change => change && decimal(change.id) && Array.isArray(change.fields)
          && change.fields.length > 0 && change.fields.length <= 32
          && change.fields.every(field => typeof field === "string"
            && field.length > 0 && field.length <= 64))) {
      return null;
    }
    return { added_count: diff.added_count, removed_count: diff.removed_count,
      changed_count: diff.changed_count, added, removed,
      changed: changed.map(change => ({ id: change.id, fields: change.fields.slice() })) };
  };
  let busy = false;
  let applyBusy = false;
  let disposed = false;
  let status = "idle";
  let response = null;
  let reviewedDiff = null;
  let frozen = null;
  let applyOutcome = null;
  let requiresRevalidation = true;
  let applyController = null;
  let dialog = null;
  const live = () => !disposed && generation === configurationImport.generation;
  el.innerHTML = "";
  el.className = "config-card";
  el.id = "config-import";
  const title = document.createElement("h3");
  title.textContent = t("config_import_title");
  title.tabIndex = -1;
  el.appendChild(title);
  const notice = document.createElement("p");
  notice.textContent = t("config_import_notice");
  el.appendChild(notice);
  const label = document.createElement("label");
  label.textContent = t("config_import_label");
  const area = document.createElement("textarea");
  area.rows = 10;
  area.spellcheck = false;
  area.maxLength = BODY_LIMIT;
  label.appendChild(area);
  el.appendChild(label);
  const validate = document.createElement("button");
  validate.type = "button";
  validate.textContent = t("config_import_validate");
  el.appendChild(validate);
  const statusLine = document.createElement("p");
  statusLine.setAttribute("role", "status");
  el.appendChild(statusLine);
  const result = document.createElement("div");
  el.appendChild(result);
  const apply = document.createElement("button");
  apply.type = "button";
  apply.textContent = t("config_import_apply_action");
  apply.hidden = true;
  apply.disabled = true;
  el.appendChild(apply);
  const applyLine = document.createElement("p");
  applyLine.setAttribute("role", "status");
  el.appendChild(applyLine);
  const statusKeys = {
    idle: "config_import_empty",
    loading: "config_import_loading",
    valid: "config_import_status_valid",
    invalid: "config_import_status_invalid",
    stale: "config_import_status_stale",
    unavailable: "config_import_status_unavailable",
    oversize: "config_import_local_oversize",
    malformed: "config_import_local_malformed",
    shape: "config_import_local_shape",
    applied: "config_import_status_applied",
  };
  const canApply = () => status === "valid" && !!frozen && !requiresRevalidation
    && !applyBusy && !configurationImport.resetBusy && live();
  const applyFailureType = e => {
    const code = e && e.body && typeof e.body.error === "string" ? e.body.error : "";
    if (code === "invalid") return "invalid";
    if (code === "stale") return "stale";
    if (code === "conflict") return "conflict";
    if (code === "busy") return "busy";
    if (code === "not_ready") return "not_ready";
    if (code === "io") return "io";
    if (e && e.status === 400) return "invalid";
    if (e && e.status === 409) return "stale";
    if (e && e.status === 403) return "not_ready";
    return "io";
  };
  const applyOutcomeText = outcome => {
    if (outcome.kind === "committed") {
      return t("config_import_apply_committed") + ": " + outcome.revision
        + " | " + t("config_import_count") + ": " + outcome.count
        + " | " + t("config_import_apply_durable") + ": "
        + (outcome.durable ? t("config_import_apply_durable_yes")
          : t("config_import_apply_durable_no"));
    }
    if (outcome.kind === "failed") {
      let text;
      if (outcome.type === "invalid") text = t("config_import_apply_failed_invalid");
      else if (outcome.type === "stale") text = t("config_import_apply_failed_stale");
      else if (outcome.type === "conflict") text = t("config_import_apply_failed_conflict");
      else if (outcome.type === "busy") text = t("config_import_apply_failed_busy");
      else if (outcome.type === "not_ready") text = t("config_import_apply_failed_not_ready");
      else text = t("config_import_apply_failed_io");
      return text + " " + t("config_import_apply_requires_revalidation");
    }
    return "";
  };
  const render = () => {
    statusLine.setAttribute("data-import-status", status);
    statusLine.textContent = t(statusKeys[status] || "config_import_status_unavailable");
    result.innerHTML = "";
    if (response) {
      const details = document.createElement("p");
      let line = t("config_import_count") + ": " + response.count
        + " | " + t("config_import_identity") + ": " + identityText(response.identity);
      if (status === "invalid" && response.valid === false) {
        line += " | " + t("config_import_field") + ": "
          + (typeof response.field === "string" && response.field.length <= 64
            ? response.field : t("config_import_unknown"))
          + " | " + t("config_import_reason") + ": "
          + (typeof response.reason === "string" && response.reason.length <= 64
            ? response.reason : t("config_import_unknown"));
      }
      details.textContent = line;
      result.appendChild(details);
    }
    if (reviewedDiff) {
      if (status !== "valid" && status !== "applied") {
        const stale = document.createElement("p");
        stale.setAttribute("role", "alert");
        stale.textContent = t("config_import_stale_note");
        result.appendChild(stale);
      }
      const idList = (labelKey, ids, count) => {
        const heading = document.createElement("p");
        heading.textContent = t(labelKey) + " (" + count + ")";
        result.appendChild(heading);
        if (!ids.length) {
          const none = document.createElement("p");
          none.textContent = t("config_import_none");
          result.appendChild(none);
          return;
        }
        const list = document.createElement("ul");
        for (const id of ids) {
          const item = document.createElement("li");
          item.textContent = t("config_import_zone") + " " + id;
          list.appendChild(item);
        }
        result.appendChild(list);
      };
      idList("config_import_added", reviewedDiff.added, reviewedDiff.added_count);
      idList("config_import_removed", reviewedDiff.removed, reviewedDiff.removed_count);
      const changedHeading = document.createElement("p");
      changedHeading.textContent = t("config_import_changed") + " (" + reviewedDiff.changed_count + ")";
      result.appendChild(changedHeading);
      if (!reviewedDiff.changed.length) {
        const none = document.createElement("p");
        none.textContent = t("config_import_none");
        result.appendChild(none);
      } else {
        const list = document.createElement("ul");
        for (const change of reviewedDiff.changed) {
          const item = document.createElement("li");
          item.textContent = t("config_import_zone") + " " + change.id + ": " + change.fields.join(", ");
          list.appendChild(item);
        }
        result.appendChild(list);
      }
    }
    apply.hidden = !(frozen && (status === "valid" || status === "applied"));
    apply.disabled = !canApply();
    if (applyOutcome && applyOutcome.kind === "pending") {
      applyLine.setAttribute("role", "status");
      applyLine.textContent = t("config_import_apply_pending");
    } else if (applyOutcome) {
      applyLine.setAttribute("role", applyOutcome.kind === "committed" ? "status" : "alert");
      applyLine.textContent = applyOutcomeText(applyOutcome);
    } else {
      applyLine.setAttribute("role", "status");
      applyLine.textContent = "";
    }
    validate.disabled = busy || applyBusy || configurationImport.resetBusy;
    area.disabled = busy || applyBusy || configurationImport.resetBusy;
    if (typeof configurationImport.onImportRender === "function") {
      configurationImport.onImportRender();
    }
  };
  const focusNode = node => { if (node && typeof node.focus === "function") node.focus(); };
  const inCard = node => !!node && (typeof el.contains === "function" ? el.contains(node) : true);
  const closeDialog = restore => {
    if (!dialog) return;
    const overlay = dialog.overlay, trigger = dialog.trigger;
    dialog = null;
    if (overlay && typeof overlay.remove === "function") overlay.remove();
    if (restore) focusNode(inCard(trigger) ? trigger : title);
  };
  const submitApply = async () => {
    if (applyBusy || !canApply()) return;
    const documentText = frozen.text;
    applyBusy = true;
    closeDialog(true);
    applyOutcome = { kind: "pending" };
    render();
    const controller = typeof AbortController === "function" ? new AbortController() : null;
    applyController = controller;
    try {
      const r = await fetch(API + "/config/owner/import/apply", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: documentText,
        signal: controller ? controller.signal : undefined,
      });
      const value = await apiResult(r);
      if (!live()) return;
      if (!value || typeof value !== "object" || value.committed !== true
          || !decimal(value.revision) || !Number.isInteger(value.count)
          || value.count < 0 || value.count > 36 || typeof value.durable !== "boolean") {
        throw new Error(t("config_import_response_invalid"));
      }
      status = "applied";
      applyOutcome = { kind: "committed", revision: value.revision,
        count: value.count, durable: value.durable };
    } catch (e) {
      if (live()) {
        const type = applyFailureType(e);
        applyOutcome = { kind: "failed", type };
        requiresRevalidation = true;
        status = type === "invalid" ? "invalid"
          : (type === "stale" || type === "conflict") ? "stale" : "unavailable";
      }
    } finally {
      if (controller && applyController === controller) applyController = null;
      if (live()) {
        applyBusy = false;
        render();
      }
    }
  };
  const openDialog = () => {
    if (dialog || !canApply()) return;
    const trigger = apply;
    const overlay = document.createElement("div");
    overlay.className = "config-import-dialog-backdrop";
    const box = document.createElement("div");
    box.className = "config-import-dialog";
    box.setAttribute("role", "dialog");
    box.setAttribute("aria-modal", "true");
    const heading = document.createElement("h3");
    heading.id = "config-import-dialog-title";
    heading.textContent = t("config_import_apply_dialog_title");
    box.setAttribute("aria-labelledby", heading.id);
    box.appendChild(heading);
    const summary = document.createElement("div");
    const addLine = (key, value) => {
      const p = document.createElement("p");
      p.textContent = t(key) + ": " + value;
      summary.appendChild(p);
    };
    addLine("config_import_count", String(frozen.count));
    addLine("config_import_apply_expected_revision", frozen.expectedRevision);
    addLine("config_import_identity", identityText(frozen.identity));
    const idLine = (key, ids) => {
      const p = document.createElement("p");
      p.textContent = t(key) + " (" + ids.length + "): "
        + (ids.length ? ids.join(", ") : t("config_import_none"));
      summary.appendChild(p);
    };
    idLine("config_import_added", frozen.diff.added);
    idLine("config_import_removed", frozen.diff.removed);
    idLine("config_import_changed", frozen.diff.changed.map(change => change.id));
    box.appendChild(summary);
    const warning = document.createElement("p");
    warning.setAttribute("role", "alert");
    warning.textContent = t("config_import_apply_warning");
    box.appendChild(warning);
    const actions = document.createElement("div");
    const cancel = document.createElement("button");
    cancel.type = "button";
    cancel.textContent = t("config_import_apply_cancel");
    const confirm = document.createElement("button");
    confirm.type = "button";
    confirm.textContent = t("config_import_apply_confirm");
    actions.appendChild(cancel);
    actions.appendChild(confirm);
    box.appendChild(actions);
    overlay.appendChild(box);
    el.appendChild(overlay);
    dialog = { overlay, box, heading, cancel, confirm, trigger };
    cancel.addEventListener("click", () => closeDialog(true));
    confirm.addEventListener("click", () => submitApply());
    box.addEventListener("keydown", event => {
      if (!event) return;
      if (event.key === "Escape") {
        if (typeof event.preventDefault === "function") event.preventDefault();
        closeDialog(true);
        return;
      }
      /* Contain focus between Cancel and Confirm; Cancel stays the default. */
      if (event.key === "Tab") {
        const nextIsCancel = event.shiftKey ?
          document.activeElement !== cancel : document.activeElement === confirm;
        if (typeof event.preventDefault === "function") event.preventDefault();
        focusNode(nextIsCancel ? cancel : confirm);
      }
    });
    focusNode(cancel);
  };
  apply.addEventListener("click", () => openDialog());
  area.addEventListener("input", () => {
    if (!frozen || busy || applyBusy) return;
    if (status === "valid" && area.value !== frozen.text) {
      status = "stale";
      requiresRevalidation = true;
      applyOutcome = null;
      render();
    }
  });
  const refuse = next => {
    status = next;
    response = null;
    applyOutcome = null;
    requiresRevalidation = true;
    render();
  };
  validate.addEventListener("click", async () => {
    if (busy || applyBusy || configurationImport.resetBusy) return;
    const pasted = area.value;
    if (pasted.trim() === "") { refuse("shape"); return; }
    if (utf8Bytes(pasted) > BODY_LIMIT) { refuse("oversize"); return; }
    let documentValue;
    try {
      documentValue = JSON.parse(pasted);
    } catch (e) {
      refuse("malformed");
      return;
    }
    if (!documentValue || typeof documentValue !== "object" || Array.isArray(documentValue)
        || documentValue.format !== "irr.config.export" || documentValue.schema !== 1
        || documentValue.units !== "ul_us" || !decimal(documentValue.expected_revision)
        || !Array.isArray(documentValue.zones)) {
      refuse("shape");
      return;
    }
    busy = true;
    validate.disabled = true;
    area.disabled = true;
    status = "loading";
    applyOutcome = null;
    requiresRevalidation = true;
    render();
    try {
      const r = await fetch(API + "/config/owner/import/validate", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: pasted,
      });
      const value = await apiResult(r);
      if (!value || typeof value !== "object" || value.permission !== false
          || value.reservation !== false || typeof value.identity !== "string"
          || !Number.isInteger(value.count) || value.count < 0 || value.count > 36) {
        throw new Error(t("config_import_response_invalid"));
      }
      if (value.valid === true) {
        const diff = readDiff(value.diff);
        if (value.identity !== "digest_match" || !diff) throw new Error(t("config_import_diff_invalid"));
        response = value;
        reviewedDiff = diff;
        frozen = { text: pasted, expectedRevision: documentValue.expected_revision,
          count: value.count, identity: value.identity, diff };
        requiresRevalidation = false;
        applyOutcome = null;
        status = "valid";
      } else if (value.valid === false) {
        response = value;
        applyOutcome = null;
        requiresRevalidation = true;
        status = "invalid";
      } else {
        throw new Error(t("config_import_response_invalid"));
      }
    } catch (e) {
      response = null;
      applyOutcome = null;
      requiresRevalidation = true;
      status = e && e.status === 409 ? "stale" : "unavailable";
    } finally {
      busy = false;
      area.disabled = false;
      render();
    }
  });
  const dispose = () => {
    if (disposed) return;
    disposed = true;
    if (applyController) {
      try { applyController.abort(); } catch (e) { /* ignore */ }
      applyController = null;
    }
    closeDialog(false);
  };
  configurationImport.disposers.push(dispose);
  configurationImport.isImportBusy = () => busy || applyBusy;
  configurationImport.renderImport = render;
  render();
}

/* WUI-19 destructive irrigation reset: a separate card from paste review. It
 * reads the owner revision before offering anything, requires the exact typed
 * phrase, sends one reviewed POST, and never retries on its own. */
function renderIrrigationReset(el, onCommitted) {
  const generation = configurationImport.generation;
  const decimal = value => typeof value === "string" && /^(0|[1-9][0-9]{0,19})$/.test(value)
    && BigInt(value) <= 18446744073709551615n;
  let disposed = false;
  let opening = false;
  let resetBusy = false;
  let dialog = null;
  let controller = null;
  let done = false;
  const live = () => !disposed && generation === configurationImport.generation;
  const focusNode = node => { if (node && typeof node.focus === "function") node.focus(); };
  const inCard = node => !!node && (typeof el.contains === "function" ? el.contains(node) : true);
  const failureType = e => {
    const code = e && e.body && typeof e.body.error === "string" ? e.body.error : "";
    if (code === "stale" || code === "conflict") return "stale";
    if (code === "busy") return "busy";
    if (code === "not_ready") return "not_ready";
    if (code === "io") return "io";
    if (e && e.status === 400) return "invalid";
    if (e && e.status === 409) return "stale";
    return "io";
  };
  const failureText = type => {
    if (type === "invalid") return t("config_reset_failed_invalid");
    if (type === "stale") return t("config_reset_failed_stale");
    if (type === "busy") return t("config_reset_failed_busy");
    if (type === "not_ready") return t("config_reset_failed_not_ready");
    return t("config_reset_failed_io");
  };
  el.innerHTML = "";
  el.className = "config-card config-reset-card";
  el.id = "config-reset";
  const title = document.createElement("h3");
  title.textContent = t("config_reset_title");
  title.tabIndex = -1;
  el.appendChild(title);
  const notice = document.createElement("p");
  notice.textContent = t("config_reset_notice");
  el.appendChild(notice);
  const action = document.createElement("button");
  action.type = "button";
  action.className = "destructive-action";
  action.textContent = t("config_reset_action");
  el.appendChild(action);
  const statusLine = document.createElement("p");
  statusLine.setAttribute("role", "status");
  el.appendChild(statusLine);
  const setStatus = (text, role) => {
    statusLine.setAttribute("role", role || "status");
    statusLine.textContent = text || "";
  };
  const update = () => {
    if (!live()) return;
    action.disabled = opening || resetBusy
      || (typeof configurationImport.isImportBusy === "function" && configurationImport.isImportBusy());
  };
  const setResetBusy = value => {
    resetBusy = value;
    if (live()) configurationImport.resetBusy = value;
    update();
    if (live() && typeof configurationImport.renderImport === "function") {
      configurationImport.renderImport();
    }
  };
  const closeDialog = restore => {
    if (!dialog) return;
    const overlay = dialog.overlay, trigger = dialog.trigger;
    dialog = null;
    if (overlay && typeof overlay.remove === "function") overlay.remove();
    if (restore) focusNode(inCard(trigger) ? trigger : title);
  };
  const openDialog = revision => {
    if (dialog || !live() || !decimal(revision)) return;
    const trigger = action;
    const overlay = document.createElement("div");
    overlay.className = "config-import-dialog-backdrop config-reset-dialog-backdrop";
    const box = document.createElement("div");
    box.className = "config-import-dialog config-reset-dialog";
    box.setAttribute("role", "dialog");
    box.setAttribute("aria-modal", "true");
    const heading = document.createElement("h3");
    heading.id = "config-reset-dialog-title";
    heading.textContent = t("config_reset_dialog_title");
    box.setAttribute("aria-labelledby", heading.id);
    box.appendChild(heading);
    const warning = document.createElement("div");
    for (const key of ["config_reset_warning_zones", "config_reset_warning_scopes",
      "config_reset_warning_preserved", "config_reset_warning_active",
      "config_reset_warning_irreversible"]) {
      const line = document.createElement("p");
      line.textContent = t(key);
      warning.appendChild(line);
    }
    warning.setAttribute("role", "alert");
    box.appendChild(warning);
    const revisionLine = document.createElement("p");
    revisionLine.textContent = t("config_reset_expected_revision") + ": " + revision;
    box.appendChild(revisionLine);
    const label = document.createElement("label");
    label.textContent = t("config_reset_phrase_label");
    const input = document.createElement("input");
    input.type = "text";
    input.autocomplete = "off";
    input.spellcheck = false;
    input.maxLength = 16;
    label.appendChild(input);
    box.appendChild(label);
    const hint = document.createElement("p");
    hint.textContent = t("config_reset_phrase_hint");
    box.appendChild(hint);
    const errorLine = document.createElement("p");
    errorLine.setAttribute("role", "status");
    box.appendChild(errorLine);
    const actions = document.createElement("div");
    const cancel = document.createElement("button");
    cancel.type = "button";
    cancel.textContent = t("config_reset_cancel");
    const refresh = document.createElement("button");
    refresh.type = "button";
    refresh.textContent = t("config_reset_refresh");
    refresh.hidden = true;
    const confirm = document.createElement("button");
    confirm.type = "button";
    confirm.className = "destructive-action";
    confirm.textContent = t("config_reset_confirm");
    confirm.disabled = true;
    actions.appendChild(cancel);
    actions.appendChild(refresh);
    actions.appendChild(confirm);
    box.appendChild(actions);
    overlay.appendChild(box);
    el.appendChild(overlay);
    dialog = { overlay, box, heading, cancel, refresh, confirm, input,
      errorLine, revisionLine, trigger, revision };
    done = false;
    const updateDialog = () => {
      if (!dialog) return;
      const phraseOk = dialog.input.value === "RESET";
      dialog.confirm.disabled = resetBusy || opening || done || !phraseOk;
      dialog.input.disabled = resetBusy || done;
      dialog.refresh.disabled = resetBusy || opening || done;
    };
    const refreshRevision = async () => {
      if (!dialog || resetBusy || opening || done) return;
      opening = true;
      dialog.errorLine.setAttribute("role", "status");
      dialog.errorLine.textContent = t("config_reset_refresh_loading");
      updateDialog();
      update();
      try {
        const owner = await getJson("/config/owner", { cache: "no-store" });
        if (!live() || !dialog) return;
        if (!owner || owner.attached !== true || owner.available !== true || !decimal(owner.revision)) {
          throw new Error(t("config_reset_revision_unavailable"));
        }
        dialog.revision = owner.revision;
        dialog.revisionLine.textContent = t("config_reset_expected_revision") + ": " + owner.revision;
        dialog.errorLine.setAttribute("role", "status");
        dialog.errorLine.textContent = "";
        dialog.refresh.hidden = true;
      } catch (e) {
        if (live() && dialog) {
          dialog.errorLine.setAttribute("role", "alert");
          dialog.errorLine.textContent = t("config_reset_refresh_failed");
        }
      } finally {
        if (live()) {
          opening = false;
          update();
          if (dialog) { dialog.refresh.disabled = false; updateDialog(); }
        }
      }
    };
    const submitReset = async () => {
      if (!dialog || resetBusy || opening || done || dialog.input.value !== "RESET"
          || !decimal(dialog.revision)) return;
      const expected = dialog.revision;
      const body = JSON.stringify({ expected_revision: expected, confirm: "RESET_IRRIGATION" });
      setResetBusy(true);
      setStatus("");
      dialog.errorLine.setAttribute("role", "status");
      dialog.errorLine.textContent = t("config_reset_pending");
      updateDialog();
      const abort = typeof AbortController === "function" ? new AbortController() : null;
      controller = abort;
      try {
        const r = await fetch(API + "/config/owner/import/reset", {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body,
          signal: abort ? abort.signal : undefined,
        });
        const value = await apiResult(r);
        if (!live()) return;
        if (!value || typeof value !== "object" || value.committed !== true
            || !decimal(value.revision) || value.count !== 0 || typeof value.durable !== "boolean") {
          throw new Error(t("config_reset_failed_io"));
        }
        done = true;
        const message = t("config_reset_success") + ": " + value.revision
          + " | " + t("config_reset_count") + ": 0"
          + " | " + t("config_import_apply_durable") + ": "
          + (value.durable ? t("config_import_apply_durable_yes") : t("config_import_apply_durable_no"))
          + " | " + t("config_reset_success_empty");
        setStatus(message);
        if (dialog) {
          dialog.errorLine.setAttribute("role", "status");
          dialog.errorLine.textContent = message;
          dialog.refresh.hidden = true;
        }
        if (typeof onCommitted === "function") onCommitted();
      } catch (e) {
        if (live()) {
          const type = failureType(e);
          if (dialog) {
            dialog.errorLine.setAttribute("role", "alert");
            dialog.errorLine.textContent = failureText(type);
            dialog.refresh.hidden = !(type === "stale");
          }
        }
      } finally {
        if (controller === abort) controller = null;
        if (live()) {
          setResetBusy(false);
          if (dialog) updateDialog();
        }
      }
    };
    input.addEventListener("input", updateDialog);
    cancel.addEventListener("click", () => closeDialog(true));
    confirm.addEventListener("click", () => submitReset());
    refresh.addEventListener("click", () => refreshRevision());
    box.addEventListener("keydown", event => {
      if (!event) return;
      if (event.key === "Escape") {
        if (typeof event.preventDefault === "function") event.preventDefault();
        closeDialog(true);
        return;
      }
      if (event.key !== "Tab") return;
      const focusable = [cancel, input, refresh, confirm]
        .filter(node => !node.disabled && !node.hidden);
      const at = focusable.indexOf(document.activeElement);
      const next = event.shiftKey
        ? focusable[(at <= 0 ? focusable.length : at) - 1]
        : focusable[(at + 1) % focusable.length];
      if (typeof event.preventDefault === "function") event.preventDefault();
      focusNode(next);
    });
    focusNode(cancel);
    updateDialog();
    update();
  };
  action.addEventListener("click", async () => {
    if (opening || resetBusy || dialog
        || (typeof configurationImport.isImportBusy === "function" && configurationImport.isImportBusy())) return;
    opening = true;
    setStatus(t("config_reset_loading"));
    update();
    try {
      const owner = await getJson("/config/owner", { cache: "no-store" });
      if (!live()) return;
      if (!owner || owner.attached !== true || owner.available !== true || !decimal(owner.revision)) {
        throw new Error(t("config_reset_revision_unavailable"));
      }
      setStatus("");
      openDialog(owner.revision);
    } catch (e) {
      if (live()) setStatus(t("config_reset_revision_unavailable"), "alert");
    } finally {
      if (live()) { opening = false; update(); }
    }
  });
  const dispose = () => {
    if (disposed) return;
    disposed = true;
    if (controller) {
      try { controller.abort(); } catch (e) { /* ignore */ }
      controller = null;
    }
    configurationImport.resetBusy = false;
    if (configurationImport.onImportRender === update) configurationImport.onImportRender = null;
    closeDialog(false);
  };
  configurationImport.disposers.push(dispose);
  configurationImport.onImportRender = update;
  update();
}

// Keep the action lock across card replacement; old controls must not send commands.
const configurationArmReview = { busy: false, sequence: 0, expiry: null,
  sample: null, sampleAt: -Infinity };

async function loadReArmReview(el, visitCurrent = () => true) {
  const review = configurationArmReview;
  const sequence = ++review.sequence;
  clearTimeout(review.expiry);
  el.innerHTML = "";
  el.hidden = false;
  el.className = "config-card";
  const title = document.createElement("h3");
  title.textContent = t("config_arm_review");
  el.appendChild(title);
  const scope = document.createElement("p");
  scope.textContent = t("config_arm_scope");
  el.appendChild(scope);
  const status = document.createElement("p");
  status.setAttribute("role", "status");
  el.appendChild(status);
  const arm = document.createElement("button");
  arm.type = "button";
  arm.textContent = t("watering_arm");
  arm.disabled = true;
  el.appendChild(arm);
  const refresh = document.createElement("button");
  refresh.type = "button";
  refresh.textContent = t("config_arm_refresh");
  el.appendChild(refresh);
  const current = () => sequence === review.sequence && visitCurrent();
  const decimal = value => typeof value === "string" && /^(0|[1-9][0-9]{0,19})$/.test(value)
    && BigInt(value) <= 18446744073709551615n;
  let revision = null, reviewedAt = -Infinity;
  // Deliver a pending Arm outcome to the latest card, not detached controls.
  review.showOutcome = message => {
    revision = null;
    arm.disabled = true;
    refresh.disabled = false;
    status.textContent = message;
  };
  const fresh = () => revision !== null && performance.now() >= reviewedAt
    && performance.now() - reviewedAt < 5000;
  const sample = async () => {
    if (!current() || review.busy) return;
    review.busy = true;
    revision = null;
    arm.disabled = refresh.disabled = true;
    clearTimeout(review.expiry);
    status.textContent = t("config_arm_loading");
    const started = performance.now();
    try {
      const owner = await getJson("/config/owner", { cache: "no-store" });
      if (!current()) return;
      if (!owner || owner.attached !== true || owner.available !== true || owner.ready !== true
          || !decimal(owner.revision) || owner.effective_revision !== owner.revision) {
        throw new Error(t("config_owner_unavailable_effective"));
      }
      const readiness = await getJson("/control/readiness", { cache: "no-store" });
      if (!current()) return;
      if (!readiness || readiness.readable !== true || readiness.effective_revision !== owner.revision
          || !decimal(readiness.observed_at_us) || typeof readiness.global_ready !== "boolean"
          || readiness.selected_zone !== null || !Array.isArray(readiness.reasons)
          || !readiness.reasons.every(reason => reason && reason.scope === "global" && typeof reason.code === "string")
          || (readiness.global_ready && readiness.reasons.length)) {
        throw new Error(t("config_readiness_invalid"));
      }
      const observed = BigInt(readiness.observed_at_us);
      if (review.sample !== null && observed < review.sample) throw new Error(t("config_readiness_backwards"));
      if (observed !== review.sample) { review.sample = observed; review.sampleAt = started; }
      reviewedAt = Math.min(started, review.sampleAt);
      status.textContent = t("config_arm_global_ready") + ": " + readiness.global_ready + " | effective_revision="
        + readiness.effective_revision + " | observed_at_us=" + readiness.observed_at_us
        + readiness.reasons.map(reason => " | " + reason.code).join("");
      if (readiness.global_ready) revision = owner.revision;
      arm.disabled = !fresh();
      if (!arm.disabled) {
        review.expiry = setTimeout(() => {
          if (!current()) return;
          revision = null;
          arm.disabled = true;
          status.textContent = t("config_arm_expired");
        }, Math.max(0, 5000 - (performance.now() - reviewedAt)));
      } else {
        status.textContent += " | " + t("config_arm_unavailable_suffix");
      }
    } catch (e) {
      if (current()) status.textContent = t("config_arm_unavailable") + ": " + e.message;
    } finally {
      review.busy = false;
      if (current()) refresh.disabled = false;
    }
  };
  refresh.addEventListener("click", sample);
  arm.addEventListener("click", async () => {
    if (!current() || review.busy || arm.disabled) return;
    if (!fresh()) {
      revision = null;
      arm.disabled = true;
      status.textContent = t("config_arm_expired");
      return;
    }
    const expected = revision;
    revision = null;
    review.busy = true;
    clearTimeout(review.expiry);
    arm.disabled = refresh.disabled = true;
    status.textContent = t("config_arm_pending");
    let message;
    try {
      const result = await postJson("/control/arm", { expected_revision: expected });
      if (!result || result.available !== true || result.ready !== true
          || result.revision !== expected || result.effective_revision !== expected) {
        throw new Error(t("config_arm_ack_invalid"));
      }
      message = t("watering_arm_ack") + " " + result.effective_revision +
        t("config_arm_ack_suffix");
    } catch (e) {
      message = e.status === 409
        ? t("config_arm_rejected") + e.message
        : t("config_arm_unknown");
    } finally {
      review.busy = false;
      review.showOutcome(message);
    }
  });
  // A replacement card may refresh later, but must not overlap a pending action.
  if (review.busy) status.textContent = t("config_arm_pending_block");
  else await sample();
}

async function loadConfigurationCard(el, path, key, render, current = () => true) {
  try {
    const value = await getJson(path);
    if (!current()) return null;
    setState({ config: Object.assign({}, state.config, { [key]: value }) });
    render(el, value);
    return value;
  } catch (e) {
    if (!current()) return null;
    render(el, null);
    el.appendChild(errorText(e));
    return null;
  }
}

async function loadConfigurationPolicy(el, current = () => true, onBlocked = null) {
  if (!current()) return configurationStalePolicy;
  const settingsRead = ++configurationSettingsReadSequence;
  const settingsFence = configurationSettingsFenceGeneration;
  const policyCurrent = () => current() && settingsRead === configurationSettingsReadSequence &&
    settingsFence === configurationSettingsFenceGeneration;
  const preserveDraft = () => {
    if (!configurationLegacyPolicyCards.has(el)) return false;
    if (policyCurrent() && typeof onBlocked === "function") onBlocked(policyCurrent);
    if (policyCurrent() && !configurationPolicyRefreshNotices.has(el)) {
      if (typeof el.querySelectorAll === "function") el.querySelectorAll("button").forEach(button => {
        button.disabled = true;
        button.setAttribute("data-policy-fenced", "true");
      });
      const notice = document.createElement("p");
      notice.setAttribute("role", "status");
      notice.textContent = t("config_policy_refresh_blocked");
      el.appendChild(notice);
      configurationPolicyRefreshNotices.add(el);
    }
    return true;
  };
  if (preserveDraft()) return configurationStalePolicy;
  try {
    const owner = await getJson("/config/owner");
    if (!policyCurrent()) return configurationStalePolicy;
    if (!owner || typeof owner.attached !== "boolean") throw new Error(t("config_owner_capability_unavailable"));
    if (owner.attached) {
      const container = document.createElement("div");
      const result = await renderOwnerConfiguration(container, owner, policyCurrent);
      if (!policyCurrent()) return configurationStalePolicy;
      if (preserveDraft()) return configurationStalePolicy;
      if (owner.available === true) setState({ config: Object.assign({}, state.config, { owner, ownerZones: result.zones }) });
      el.innerHTML = "";
      el.appendChild(container);
      return result;
    }
    const [zones, vcConfig, settings] = await Promise.all([
      getJson("/config/zones"),
      getJson("/config/vc"),
      getJson("/config/settings"),
    ]);
    if (!policyCurrent()) return configurationStalePolicy;
    if (preserveDraft()) return configurationStalePolicy;
    if (settings && typeof settings === "object" && !Array.isArray(settings) &&
        typeof settings.write_fenced === "boolean" &&
        configurationLegacyFields.settings.every(key => key === "diagnostic_mode" ? typeof settings[key] === "boolean" : Number.isSafeInteger(settings[key]))) {
      configurationSettingsServerFenced = settings.write_fenced;
    }
    setState({ config: Object.assign({}, state.config, { zones, vcConfig, settings }) });
    renderConfiguration(el, { zones, vcConfig, settings });
    configurationLegacyPolicyCards.add(el);
    if (configurationSaveOutcome.settings) configurationSaveNotice("settings", configurationSaveOutcome.settings);
    return { owner, zones, vcConfig, settings };
  } catch (e) {
    if (!policyCurrent()) return configurationStalePolicy;
    if (preserveDraft()) return configurationStalePolicy;
    el.innerHTML = "";
    el.appendChild(errorText(e));
    return null;
  }
}

async function renderOwnerConfiguration(el, owner, current = () => true) {
  el.className = "config-card";
  const title = document.createElement("h3");
  title.textContent = t("config_zones");
  el.appendChild(title);
  const notice = document.createElement("p");
  notice.textContent = t("config_owner_readonly");
  el.appendChild(notice);
  if (owner.available !== true) {
    const unavailable = document.createElement("p");
    unavailable.textContent = t("status_unavailable");
    el.appendChild(unavailable);
    return { owner, zones: [] };
  }
  const decimal = value => typeof value === "string" && /^(0|[1-9][0-9]{0,19})$/.test(value)
    && BigInt(value) <= 18446744073709551615n;
  if (!decimal(owner.revision)) throw new Error(t("config_owner_revision_invalid"));
  const zones = [], ids = new Set();
  let offset = 0, total;
  do {
    const page = await getJson("/config/owner/zones?offset=" + offset + "&expected_revision=" + owner.revision);
    if (!current()) return null;
    if (!page || page.available !== true || page.revision !== owner.revision || page.offset !== offset
        || !Number.isInteger(page.total) || page.total < 0 || page.total > 36
        || (total !== undefined && page.total !== total) || !Array.isArray(page.zones)
        || page.zones.length > 4 || offset + page.zones.length > page.total) {
      throw new Error(t("config_owner_page_invalid"));
    }
    total = page.total;
    for (const zone of page.zones) {
      if (!zone || !decimal(zone.id) || zone.id === "0" || ids.has(zone.id)
          || !Number.isInteger(zone.pc_serial) || zone.pc_serial < 1 || zone.pc_serial > 0xffffffff
          || !Number.isInteger(zone.vc_serial) || zone.vc_serial < 0 || zone.vc_serial > 0xffffffff
          || !Number.isInteger(zone.outlet) || zone.outlet < 0 || zone.outlet > 3
          || ![0, 1, 2].includes(zone.policy)) throw new Error(t("config_owner_zone_invalid"));
      ids.add(zone.id);
      zones.push(zone);
    }
    const end = offset + page.zones.length;
    if (page.next_offset !== (end === total ? null : end) || (end < total && end <= offset)) {
      throw new Error(t("config_owner_continuation_invalid"));
    }
    offset = page.next_offset;
  } while (offset !== null);
  const revision = document.createElement("p");
  revision.textContent = t("config_revision") + ": " + owner.revision;
  el.appendChild(revision);
  const list = document.createElement("ul");
  for (const zone of zones) {
    const item = document.createElement("li");
    item.textContent = t("config_zone_label") + " " + zone.id + ": PC " + zone.pc_serial +
      " / VC " + zone.vc_serial + " / " + t("config_outlet") + " " + zone.outlet +
      " / " + t("watering_policy_choice_policy_" + zone.policy);
    list.appendChild(item);
  }
  el.appendChild(list);
  if (!zones.length) {
    const empty = document.createElement("p");
    empty.textContent = t("config_unconfigured");
    el.appendChild(empty);
  }
  return { owner, zones };
}

function renderConfiguration(el, cfg) {
  el.innerHTML = "";

  const vcConfigCard = document.createElement("div");
  renderVcConfig(vcConfigCard, cfg.zones.zones || [], cfg.vcConfig, saveVcConfig);
  el.appendChild(vcConfigCard);

  const settingsCard = document.createElement("div");
  renderSettings(settingsCard, cfg.settings, saveSettings);
  el.appendChild(settingsCard);

  const zonesCard = document.createElement("div");
  zonesCard.className = "config-card";
  const zonesTitle = document.createElement("h3");
  zonesTitle.textContent = t("config_zones");
  zonesCard.appendChild(zonesTitle);
  const zonesState = document.createElement("p");
  zonesState.textContent = t("config_status") + ": "
    + (cfg.zones.configured ? t("config_configured") : t("config_unconfigured"));
  zonesCard.appendChild(zonesState);
  const zonesList = document.createElement("ul");
  for (const z of cfg.zones.zones || []) {
    const zoneItem = document.createElement("li");
    const heading = document.createElement("strong");
    heading.textContent = t("config_network") + " " + z.id;
    zoneItem.appendChild(heading);
    const vcList = document.createElement("ul");
    for (const vc of z.vcs || []) {
      const vcItem = document.createElement("li");
      vcItem.textContent = t("config_vc") + " " + vc.serial;
      vcList.appendChild(vcItem);
    }
    zoneItem.appendChild(vcList);
    zonesList.appendChild(zoneItem);
  }
  zonesCard.appendChild(zonesList);
  el.appendChild(zonesCard);
}


function wifiCredentialBytes(value) {
  let bytes = 0;
  for (let i = 0; i < value.length; i++) {
    const c = value.charCodeAt(i);
    if (c < 0x20 || c === 0x7f) return -1;
    if (c >= 0xd800 && c <= 0xdbff) {
      const next = value.charCodeAt(++i);
      if (!(next >= 0xdc00 && next <= 0xdfff)) return -1;
      bytes += 4;
    } else if (c >= 0xdc00 && c <= 0xdfff) return -1;
    else bytes += c < 0x80 ? 1 : c < 0x800 ? 2 : 3;
  }
  return bytes;
}

function renderProvisioning(el, info) {
  el.innerHTML = "";
  el.className = "config-card";
  const title = document.createElement("h3");
  title.textContent = t("config_wifi");
  el.appendChild(title);

  const status = document.createElement("p");
  status.textContent = t("config_wifi_status") + ": "
    + (info ? t("wifi_status_" + (info.status || "disconnected")) : t("status_unavailable"));
  el.appendChild(status);

  const ssidLabel = document.createElement("label");
  ssidLabel.textContent = t("config_wifi_ssid");
  const ssid = document.createElement("input");
  ssid.value = info ? info.ssid || "" : "";
  ssidLabel.appendChild(ssid);
  el.appendChild(ssidLabel);

  const passLabel = document.createElement("label");
  passLabel.textContent = t("config_wifi_passphrase");
  const pass = document.createElement("input");
  pass.type = "password";
  pass.placeholder = info && info.passphrase_set ? t("config_wifi_keep_pass") : "";
  passLabel.appendChild(pass);
  el.appendChild(passLabel);

  const clearLabel = document.createElement("label");
  const clear = document.createElement("input");
  clear.type = "checkbox";
  clearLabel.appendChild(clear);
  clearLabel.appendChild(document.createTextNode(t("config_wifi_clear_pass")));
  el.appendChild(clearLabel);
  const warning = document.createElement("p");
  warning.setAttribute("role", "alert");
  el.appendChild(warning);
  for (const [input, message] of [[ssid, "config_wifi_ssid_invalid"],
    [pass, "config_wifi_passphrase_invalid"]]) {
    input.addEventListener("paste", event => {
      if (event.clipboardData && Array.from(event.clipboardData.types).includes("text/plain")
          && wifiCredentialBytes(event.clipboardData.getData("text/plain")) < 0) {
        event.preventDefault();
        warning.textContent = t(message);
      }
    });
  }

  const save = document.createElement("button");
  save.type = "button";
  save.textContent = t("config_wifi_save");
  // The durable network counter is uint32, so a JSON number is exact here.
  let editable = !!info && Number.isInteger(info.revision)
    && info.revision >= 0 && info.revision < 0xfffffffe;
  let busy = false;
  save.disabled = !editable;
  const reload = document.createElement("button");
  reload.type = "button";
  reload.textContent = t("config_wifi_reload");
  reload.addEventListener("click", async () => {
    if (busy) return;
    busy = true;
    editable = false;
    save.disabled = true;
    reload.disabled = true;
    ssid.disabled = pass.disabled = clear.disabled = true;
    try {
      renderProvisioning(el, await getJson("/config/network"));
    } catch (e) {
      warning.textContent = t("config_wifi_reload_failed");
      busy = false;
      reload.disabled = false;
      report(e);
    }
  });
  save.addEventListener("click", async () => {
    if (busy || !editable) return;
    if (clear.checked && pass.value) {
      warning.textContent = t("config_wifi_clear_conflict");
      return;
    }
    const ssidBytes = wifiCredentialBytes(ssid.value);
    if (ssidBytes < 1 || ssidBytes > 32) {
      warning.textContent = t("config_wifi_ssid_invalid");
      return;
    }
    const passBytes = wifiCredentialBytes(pass.value);
    if (passBytes < 0 || (passBytes !== 0 && (passBytes < 8 || passBytes > 64))) {
      warning.textContent = t("config_wifi_passphrase_invalid");
      return;
    }
    warning.textContent = "";
    busy = true;
    save.disabled = true;
    reload.disabled = true;
    ssid.disabled = pass.disabled = clear.disabled = true;
    try {
      const patch = { ssid: ssid.value, expected_revision: info.revision };
      if (clear.checked || pass.value) patch.passphrase = pass.value;
      const saved = await postJson("/config/network", patch);
      if (!saved || typeof saved !== "object" || Array.isArray(saved)
          || saved.revision !== info.revision + 1 || saved.ssid !== patch.ssid
          || typeof saved.passphrase_set !== "boolean"
          || (Object.hasOwn(patch, "passphrase") && saved.passphrase_set !== !!patch.passphrase)
          || (!Object.hasOwn(patch, "passphrase") && typeof info.passphrase_set === "boolean"
              && saved.passphrase_set !== info.passphrase_set)
          || !["host_snapshot", "ephemeral", "unconfigured"].includes(saved.persistence_scope)
          || typeof saved.write_fenced !== "boolean" || typeof saved.system_fault !== "boolean"
          || typeof saved.state !== "string" || typeof saved.status !== "string"
          || typeof saved.url !== "string") throw new Error("Invalid network acknowledgement");
      renderProvisioning(el, saved);
    } catch (e) {
      // A lost response may already have committed. Never rebase or replay edits.
      editable = false;
      busy = false;
      reload.disabled = false;
      pass.value = "";
      clear.checked = false;
      warning.textContent = e.status === 409 ? t("config_wifi_conflict") : t("config_wifi_save_unknown");
      report(e);
    }
  });
  el.appendChild(save);
  el.appendChild(reload);

  /* Honest local-access panel: no fabricated QR image or invented status. */
  const access = document.createElement("div");
  access.className = "local-access";
  const stateLine = document.createElement("p");
  stateLine.textContent = t("config_access_state") + ": " +
    (info && typeof info.state === "string" && info.state ? info.state : t("status_unavailable"));
  access.appendChild(stateLine);
  const url = info && typeof info.url === "string" ? info.url : "";
  const valid = /^https?:\/\/[^\s]+$/i.test(url);
  const urlLine = document.createElement("p");
  urlLine.className = "wifi-url";
  urlLine.textContent = valid ? t("config_wifi_url") + ": " + url : t("config_wifi_no_url");
  access.appendChild(urlLine);
  if (valid) {
    const link = document.createElement("code");
    link.className = "local-access-url";
    link.textContent = url;
    access.appendChild(link);
    const copy = document.createElement("button");
    copy.type = "button";
    copy.textContent = t("config_access_copy");
    const canCopy = typeof navigator !== "undefined" && navigator.clipboard
      && typeof navigator.clipboard.writeText === "function";
    copy.disabled = !canCopy;
    const copied = document.createElement("span");
    copied.setAttribute("role", "status");
    copy.addEventListener("click", async () => {
      if (!canCopy) return;
      try {
        await navigator.clipboard.writeText(url);
        copied.textContent = t("config_access_copied");
      } catch (e) {
        copied.textContent = t("config_access_copy_failed");
      }
    });
    access.appendChild(copy);
    access.appendChild(copied);
  }
  if (info && info.write_fenced === true) {
    const fenced = document.createElement("p");
    fenced.setAttribute("role", "alert");
    fenced.textContent = t("config_access_fenced");
    access.appendChild(fenced);
  }
  el.appendChild(access);
}

function renderNetwork(el, network) {
  el.className = "config-card";
  const title = document.createElement("h3");
  title.textContent = t("config_network_status");
  el.appendChild(title);

  if (!network) {
    const p = document.createElement("p");
    p.textContent = t("status_unavailable");
    el.appendChild(p);
    return;
  }

  const bus = document.createElement("p");
  bus.className = "network-bus network-bus-" + (network.bus || "unknown");
  bus.textContent = t("network_bus") + ": " + t("network_bus_" + (network.bus || "unknown"));
  el.appendChild(bus);

  const found = document.createElement("p");
  found.textContent = (network.pc_count || 0) + " " + t("network_pc_short")
    + " / " + (network.vc_count || 0) + " " + t("network_vc_short");
  el.appendChild(found);

  const list = document.createElement("ul");
  for (const pc of network.pcs || []) {
    const li = document.createElement("li");
    li.className = pc.online ? "status-online" : "status-offline";
    li.textContent = "PC " + pc.serial + " — "
      + (pc.online ? t("status_online") : t("status_offline"));
    list.appendChild(li);
  }
  for (const vc of network.vcs || []) {
    const li = document.createElement("li");
    li.className = vc.online ? "status-online" : "status-offline";
    li.textContent = "VC " + vc.serial + " (" + t("config_network") + " " + vc.line + ") — "
      + (vc.online ? t("status_online") : t("status_offline"));
    list.appendChild(li);
  }
  el.appendChild(list);
}

function renderSetupChecklist(el, provisioning, network, policy) {
  el.innerHTML = "";
  el.className = "config-card";
  el.id = "config-setup";
  const title = document.createElement("h3");
  title.textContent = t("config_setup_title");
  el.appendChild(title);
  const intro = document.createElement("p");
  intro.textContent = t("config_setup_notice");
  el.appendChild(intro);
  const stateLabels = {
    complete: t("config_setup_state_complete"),
    incomplete: t("config_setup_state_incomplete"),
    unavailable: t("config_setup_state_unavailable"),
  };
  const rows = buildSetupRows(provisioning, network, policy);
  const list = document.createElement("ul");
  list.className = "config-setup-list";
  const views = {};
  for (const row of rows) {
    const item = document.createElement("li");
    item.id = "config-setup-" + row.id;
    item.setAttribute("data-check-id", row.id);
    item.setAttribute("data-setup-state", row.state);
    item.className = "config-setup-" + row.state;
    const label = document.createElement("strong");
    label.textContent = row.label;
    item.appendChild(label);
    const value = document.createElement("span");
    value.textContent = " " + stateLabels[row.state];
    item.appendChild(value);
    let detail = null;
    if (row.detail) {
      detail = document.createElement("p");
      detail.textContent = row.detail;
      item.appendChild(detail);
    }
    if (row.link) item.appendChild(setupStatusLink(row.id));
    views[row.id] = { item, value, detail, state: row.state };
    list.appendChild(item);
  }
  el.appendChild(list);
  const complete = rows.every(row => row.state === "complete");
  const notice = document.createElement("p");
  notice.setAttribute("role", complete ? "status" : "alert");
  notice.className = complete ? "config-setup-complete" : "config-setup-disarmed";
  notice.textContent = complete ? t("config_setup_complete") : t("config_setup_disarmed");
  el.appendChild(notice);
  const refresh = document.createElement("button");
  refresh.type = "button";
  refresh.textContent = t("config_setup_budget_refresh");
  refresh.addEventListener("click", () => { if (configurationBudgetCanRead()) loadConfigurationBudget(); });
  el.appendChild(refresh);
  configurationSetupViews.set(el, { rows: views, notice, refresh });
}

function invalidateSetupPolicy(el) {
  const view = configurationSetupViews.get(el);
  if (!view) return;
  for (const id of ["mapping", "calibration"]) {
    const row = view.rows[id];
    if (!row) continue;
    row.item.setAttribute("data-setup-state", "unavailable");
    row.state = "unavailable";
    row.item.className = "config-setup-unavailable";
    row.value.textContent = " " + t("config_setup_state_unavailable");
    if (row.detail) { row.detail.remove(); row.detail = null; }
  }
  view.notice.setAttribute("role", "alert");
  view.notice.className = "config-setup-disarmed";
  view.notice.textContent = t("config_setup_disarmed");
}

function invalidateSetupTank() {
  configurationBudgetConnectionChanged();
}

function updateSetupTank() {
  const view = configurationBudget.card && configurationSetupViews.get(configurationBudget.card);
  if (!view) return;
  const row = view.rows.tank;
  if (!row) return;
  const budget = configurationBudgetCurrent();
  const status = !budget || budget.uncertain ? "unavailable" : budget.tank_known ? "complete" : "incomplete";
  row.state = status;
  row.item.setAttribute("data-setup-state", status);
  row.item.className = "config-setup-" + status;
  row.value.textContent = " " + t("config_setup_state_" + status);
  if (row.detail) { row.detail.remove(); row.detail = null; }
  if (status !== "unavailable") {
    row.detail = document.createElement("p");
    row.detail.textContent = t("config_setup_tank_detail");
    row.item.appendChild(row.detail);
  }
  view.refresh.disabled = !configurationBudgetCanRead();
  const timeRow = view.rows["controller-time"];
  if (timeRow) {
    const time = setupTimeState();
    timeRow.state = time;
    timeRow.item.setAttribute("data-setup-state", time);
    timeRow.item.className = "config-setup-" + time;
    timeRow.value.textContent = " " + t("config_setup_state_" + time);
  }
  clearTimeout(configurationTimeExpiry);
  configurationTimeExpiry = null;
  if (timeRow && (timeRow.state === "complete" || timeRow.state === "incomplete")) {
    const remaining = STATUS_MAX_AGE_MS - (performance.now() - statusReceivedAt);
    configurationTimeExpiry = setTimeout(() => {
      configurationTimeExpiry = null;
      if (configurationBudget.active && !configurationTimeSuspended && !document.hidden &&
          (typeof currentRoute !== "function" || currentRoute() === "configuration")) updateSetupTank();
    }, remaining);
  }
  const complete = Object.values(view.rows).every(item => item.state === "complete");
  view.notice.setAttribute("role", complete ? "status" : "alert");
  view.notice.className = complete ? "config-setup-complete" : "config-setup-disarmed";
  view.notice.textContent = t(complete ? "config_setup_complete" : "config_setup_disarmed");
}

function setupTimeState() {
  if (!configurationBudget.active || configurationTimeSuspended || document.hidden ||
      (typeof currentRoute === "function" && currentRoute() !== "configuration")) return "unavailable";
  const status = state && state.status;
  const age = typeof statusReceivedAt === "number" ? performance.now() - statusReceivedAt : NaN;
  if (!status || !Number.isFinite(age) || age < 0 || age >= STATUS_MAX_AGE_MS ||
      (configurationTimeRequestFence !== null &&
        (typeof statusRecordedRequestSequence !== "number" || statusRecordedRequestSequence <= configurationTimeRequestFence))) return "unavailable";
  if (status.time_valid === false) return "incomplete";
  return status.time_valid === true &&
    typeof statusClockNow === "function" && statusClockNow() ? "complete" : "unavailable";
}

function buildSetupRows(provisioning, network, policy) {
  const budget = configurationBudgetCurrent();
  const validUrl = !!provisioning && typeof provisioning.url === "string"
    && /^https?:\/\/[^\s]+$/i.test(provisioning.url);
  let access = "unavailable";
  let accessDetail = "";
  if (provisioning) {
    access = provisioning.state === "connected" && validUrl ? "complete" : "incomplete";
    if (provisioning.passphrase_set === true) {
      accessDetail = t("config_wifi_keep_pass") + "; " + t("config_wifi_clear_pass");
    }
  }

  const time = setupTimeState();

  let discovery = "unavailable";
  let discoveryDetail = "";
  if (network && Number.isInteger(network.pc_count) && network.pc_count >= 0
      && Number.isInteger(network.vc_count) && network.vc_count >= 0) {
    discovery = network.pc_count + network.vc_count > 0 ? "complete" : "incomplete";
    discoveryDetail = network.pc_count + " " + t("network_pc_short")
      + " / " + network.vc_count + " " + t("network_vc_short");
  }

  let mapping = "unavailable";
  const owner = policy && policy.owner;
  if (policy && owner && owner.attached === true) {
    if (owner.available === true && Array.isArray(policy.zones)) {
      mapping = policy.zones.length ? "complete" : "incomplete";
    }
  } else if (policy && owner && owner.attached === false) {
    const zones = policy.zones;
    if (zones && typeof zones.configured === "boolean" && Array.isArray(zones.zones)) {
      mapping = zones.configured === true && zones.zones.length > 0 ? "complete" : "incomplete";
    }
  }

  let tank = "unavailable";
  if (budget && typeof budget.tank_known === "boolean") {
    tank = budget.uncertain ? "unavailable" : (budget.tank_known ? "complete" : "incomplete");
  }

  let calibration = "unavailable";
  const vcs = policy && policy.vcConfig && Array.isArray(policy.vcConfig.vcs)
    ? policy.vcConfig.vcs : null;
  if (vcs) {
    calibration = vcs.length > 0 && vcs.every(vc => vc
      && Number.isFinite(vc.calib_gain) && Number.isFinite(vc.calib_offset))
      ? "complete" : "incomplete";
  }

  return [
    { id: "local-access", label: t("config_setup_local_access"), state: access, detail: accessDetail },
    { id: "controller-time", label: t("config_setup_time"), state: time, link: true },
    { id: "discovery", label: t("config_setup_discovery"), state: discovery, detail: discoveryDetail, link: true },
    { id: "mapping", label: t("config_setup_mapping"), state: mapping },
    { id: "tank", label: t("config_setup_tank"), state: tank,
      detail: tank === "unavailable" ? "" : t("config_setup_tank_detail"), link: true },
    { id: "calibration", label: t("config_setup_calibration"), state: calibration,
      detail: calibration === "unavailable" ? "" : t("config_setup_calibration_detail"), link: true },
  ];
}

function setupStatusLink(row) {
  const link = document.createElement("a");
  link.className = "link-button";
  link.setAttribute("href", "#system-checks");
  link.setAttribute("data-return", "#configuration");
  link.setAttribute("title", t("config_setup_return_hint"));
  link.textContent = t("config_setup_open_status");
  link.addEventListener("click", event => {
    if (event.defaultPrevented || event.button !== 0 || event.metaKey || event.ctrlKey || event.shiftKey || event.altKey) return;
    if (!window.confirm(t("config_setup_discard_warning"))) { event.preventDefault(); return; }
    discardConfigurationVisit();
    setupChecksContext = { row, stage: "outbound", url: location.pathname + location.search };
    diagnosticsChecksFocus = "system-checks";
  });
  return link;
}

async function saveVcConfig(patch) {
  await configurationLegacySave("vc", patch);
}

async function saveSettings(patch) {
  await configurationLegacySave("settings", patch);
}

const configurationLegacyFields = {
  vc: ["serial", "calib_gain", "calib_offset", "valve_cycles", "valve_open_us", "tolerance_pct", "alarm_pct", "diag_pressure_low", "diag_pressure_high"],
  settings: ["diagnostic_mode", "battery_alarm_pct", "battery_warn_pct", "pressure_tolerance_pct", "pressure_alarm_pct", "flow_tolerance_pct", "temp_tolerance_mc", "poll_period_ms", "timeout_ms", "retry_delay_ms"],
};

async function configurationLegacySave(operation, input) {
  const fields = configurationLegacyFields[operation];
  if (!input || typeof input !== "object" || Array.isArray(input) || !Object.keys(input).length ||
      !Object.keys(input).every(key => fields.includes(key)) ||
      (operation === "vc" && (typeof input.serial !== "string" || !input.serial))) return;
  const patch = Object.assign({}, input);
  if (!configurationBeginSave(operation)) return;
  let outcome = "uncertain";
  try {
    const response = await fetch(API + (operation === "vc" ? "/config/vc" : "/config/settings"), {
      method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(patch),
    });
    if (response.status !== 200 && response.status !== 400 && !(operation === "vc" && response.status === 404)) throw new Error("Unqualified save response");
    const result = await apiResult(response);
    const valid = result && typeof result === "object" && !Array.isArray(result) &&
      fields.every(key => key === "serial" ? typeof result[key] === "string" :
        key === "diagnostic_mode" ? typeof result[key] === "boolean" : Number.isSafeInteger(result[key])) &&
      (operation !== "settings" || typeof result.write_fenced === "boolean") &&
      Object.keys(patch).every(key => result[key] === patch[key]);
    if (valid) {
      outcome = "success";
      if (operation === "settings" && result.write_fenced === true) {
        configurationSettingsServerFenced = true;
        configurationSettingsFenceGeneration++;
      }
    }
  } catch (e) {
    if (e.status === 400 && e.body && !Array.isArray(e.body) && e.body.error === "bad_request" &&
        Object.keys(e.body).length === 1) outcome = "rejected";
    if (operation === "vc" && e.status === 404 && e.body && !Array.isArray(e.body) &&
        e.body.error === "not_found" && Object.keys(e.body).length === 1) {
      outcome = "topology";
    }
    report(e);
  }
  if (outcome !== "uncertain") {
    const key = "config-save-uncertain-" + operation;
    try {
      if (sessionStorage.getItem(key) !== "1") throw new Error("save marker missing");
      const terminal = outcome === "topology" ? "topology" : "done";
      sessionStorage.setItem(key, terminal);
      if (sessionStorage.getItem(key) !== terminal) throw new Error("terminal marker not verified");
    } catch (e) {
      outcome = "persistence";
    }
  }
  configurationSaveOutcome[operation] = outcome;
  configurationSaveNotice(operation, outcome);
}

function configurationSaveFenced(operation) {
  if (["pending", "uncertain", "storage", "persistence", "topology"].includes(configurationSaveOutcome[operation]) ||
      (operation === "settings" && configurationSettingsServerFenced)) return true;
  try { const marker = sessionStorage.getItem("config-save-uncertain-" + operation); return marker !== null && marker !== "done"; }
  catch (e) { return true; }
}

function configurationBeginSave(operation) {
  if (configurationSaveFenced(operation)) { configurationSaveNotice(operation, configurationSaveOutcome[operation] || "storage"); return false; }
  const key = "config-save-uncertain-" + operation;
  try {
    const previous = sessionStorage.getItem(key);
    if (previous !== null && previous !== "done") { configurationSaveNotice(operation, "uncertain"); return false; }
    sessionStorage.setItem(key, "1");
    if (sessionStorage.getItem(key) !== "1") throw new Error("save marker not retained");
  } catch (e) {
    configurationSaveNotice(operation, "storage");
    return false;
  }
  configurationSaveNotice(operation, "pending");
  return true;
}

function configurationSaveNotice(operation, outcome) {
  configurationSaveOutcome[operation] = outcome;
  if (typeof location !== "undefined" && location.hash !== "#configuration") return;
  const el = document.getElementById("configuration-content");
  if (typeof el.querySelectorAll === "function") {
    el.querySelectorAll('[data-config-save="' + operation + '"]').forEach(button => {
      button.disabled = configurationSaveFenced(operation) || button.getAttribute("data-service-fenced") === "true" ||
        button.getAttribute("data-policy-fenced") === "true";
    });
  }
  let notice = configurationSaveNotices[operation];
  if (!notice) {
    notice = document.createElement("p");
    notice.setAttribute("role", "status");
    el.appendChild(notice);
    configurationSaveNotices[operation] = notice;
  }
  notice.textContent = t(operation === "vc" ? "config_save_vc" : "config_save_settings") + ": " +
    t({ storage: "config_save_storage_notice", persistence: "config_save_persistence_notice", topology: "config_save_topology_notice",
      pending: "config_save_pending_notice", success: "config_save_refresh_notice",
      rejected: "config_save_rejected_notice", uncertain: "config_save_unknown_notice" }[outcome]) +
    " " + t("config_save_tab_scope") +
    (operation === "settings" && configurationSettingsServerFenced ? " " + t("config_save_server_fenced") : "");
}
