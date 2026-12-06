/* System Checks section: self-test scenarios (minimal/medium/maximum). */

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

async function loadSystemChecks() {
  const el = document.getElementById("system-checks-content");
  try {
    const checkrun = await getJson("/check-runs");
    setState({ checkrun: checkrun });
    let owner = null, ownerError = null;
    try { owner = await getJson("/config/owner"); }
    catch (e) { ownerError = e; }
    renderSystemChecks(el, checkrun, owner, ownerError);
  } catch (e) {
    el.innerHTML = "";
    el.appendChild(errorText(e));
  }
}

function renderSystemChecks(el, checkrun, owner, ownerError) {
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
  const allowed = legacy(owner);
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
      update();
    });
    btn.setAttribute("aria-pressed", "false");
    presetButtons.push(btn);
    presetRow.appendChild(btn);
  }
  card.appendChild(presetRow);

  const scope = document.createElement("p");
  scope.textContent = "Select a preset to prepare a draft. Selecting does not start checks.";
  card.appendChild(scope);
  const hydraulicWarning = document.createElement("p");
  hydraulicWarning.textContent = "Hydraulic checks can operate pumps and valves and use water. Execution is unavailable: this service does not provide scoped authorization, water/runtime bounds and safe cancellation evidence. Consent alone cannot enable it.";
  card.appendChild(hydraulicWarning);
  const consentLabel = document.createElement("label");
  const consent = document.createElement("input");
  consent.type = "checkbox"; consent.checked = false;
  consentLabel.appendChild(consent);
  consentLabel.appendChild(document.createTextNode(" I have prepared the hydraulic path and explicitly opt in to the displayed hydraulic scope. This is not permission to bypass service gates."));
  card.appendChild(consentLabel);
  const reviewBtn = document.createElement("button");
  reviewBtn.type = "button"; reviewBtn.textContent = "Review selected checks";
  card.appendChild(reviewBtn);
  const startBtn = document.createElement("button");
  startBtn.type = "button"; startBtn.textContent = "Confirm and run reviewed checks";
  card.appendChild(startBtn);
  const gate = document.createElement("p");
  gate.textContent = allowed ? "Starts remain subject to the check service's safety and busy gates." :
    "Check starts are unavailable: the legacy check service cannot run in owner mode, or service availability is unknown.";
  card.appendChild(gate);
  if (ownerError) card.appendChild(errorText(ownerError));
  const notice = document.createElement("div");
  notice.setAttribute("role", "status");
  card.appendChild(notice);
  const update = () => {
    const hydraulic = draft === "maximum";
    consent.disabled = busy || !hydraulic;
    reviewBtn.disabled = busy || !draft || (hydraulic && !consent.checked);
    // The current API has no safe hydraulic contract. Never infer one from consent.
    startBtn.disabled = busy || !reviewed || !allowed || hydraulic;
    cancelBtn.disabled = busy || !checkrun || checkrun.status !== "running";
    presetButtons.forEach(button => { button.disabled = busy; });
  };
  consent.addEventListener("change", () => { reviewed = false; update(); });
  reviewBtn.addEventListener("click", () => {
    if (busy || !draft || (draft === "maximum" && !consent.checked)) return;
    reviewed = true;
    notice.textContent = "Reviewed scope: " + checkPresets[draft].map(stageLabel).join(", ") +
      (draft === "maximum" ? ". Hydraulic execution remains unavailable." : !allowed ?
        ". Execution is unavailable for this service." : ". Confirm to submit once; no automatic retry.");
    update();
  });
  startBtn.addEventListener("click", async () => {
    if (busy || !reviewed || !allowed || !draft || draft === "maximum") return;
    const ids = checkPresets[draft].slice();
    busy = true; reviewed = false; consent.checked = false; notice.innerHTML = ""; update();
    try {
      if (!legacy(await getJson("/config/owner"))) throw new Error("Check service unavailable in owner mode or availability unknown.");
      await postJson("/check-runs", { checks: ids });
      await loadSystemChecks();
    } catch (e) {
      notice.appendChild(errorText(e));
      const warning = document.createElement("p");
      warning.textContent = "Run not confirmed. Inspect current run status before another attempt; the request may have reached the service.";
      notice.appendChild(warning);
    } finally { busy = false; update(); }
  });

  const cancelBtn = document.createElement("button");
  cancelBtn.type = "button";
  cancelBtn.textContent = t("diagnostics_cancel");
  cancelBtn.addEventListener("click", async () => {
    if (busy || !checkrun || checkrun.status !== "running") return;
    busy = true; reviewed = false; consent.checked = false; notice.innerHTML = ""; update();
    try {
      await postJson("/check-runs/cancel", {});
      await loadSystemChecks();
    } catch (e) { notice.appendChild(errorText(e)); }
    finally { busy = false; update(); }
  });
  card.appendChild(cancelBtn);

  const report = document.createElement("div");
  report.className = "check-report";
  card.appendChild(report);

  el.appendChild(card);
  renderCheckReport(report, checkrun);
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

  const results = (checkrun.results || []).map((r) =>
    stageLabel(r.id) + ": " + (r.pass ? "PASS" : "FAIL")
      + (r.skipped ? " (skipped)" : "")
      + (r.supported ? "" : " (unsupported)"));
  appendCheck(dl, t("diagnostics_results"), results.join("; ") || "\u2014");
  el.appendChild(dl);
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
