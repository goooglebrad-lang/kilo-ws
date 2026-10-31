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
    renderSystemChecks(el, checkrun);
  } catch (e) {
    el.innerHTML = "";
    el.appendChild(errorText(e));
  }
}

function renderSystemChecks(el, checkrun) {
  el.innerHTML = "";

  const card = document.createElement("div");
  card.className = "config-card";

  const title = document.createElement("h3");
  title.textContent = t("system_checks_title");
  card.appendChild(title);

  const presetRow = document.createElement("div");
  presetRow.className = "debug-actions";
  for (const name of ["minimal", "medium", "maximum"]) {
    const btn = document.createElement("button");
    btn.type = "button";
    btn.textContent = t("check_preset_" + name);
    btn.addEventListener("click", () => startPreset(name));
    presetRow.appendChild(btn);
  }
  card.appendChild(presetRow);

  const cancelBtn = document.createElement("button");
  cancelBtn.type = "button";
  cancelBtn.textContent = t("diagnostics_cancel");
  cancelBtn.addEventListener("click", () => cancelChecks());
  card.appendChild(cancelBtn);

  const report = document.createElement("div");
  report.className = "check-report";
  card.appendChild(report);

  el.appendChild(card);
  renderCheckReport(report, checkrun);
}

async function startPreset(name) {
  const ids = checkPresets[name] || [];
  try {
    await postJson("/check-runs", { checks: ids });
    await loadSystemChecks();
  } catch (e) {
    report(e);
  }
}

async function cancelChecks() {
  try {
    await postJson("/check-runs/cancel", {});
    await loadSystemChecks();
  } catch (e) {
    report(e);
  }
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
