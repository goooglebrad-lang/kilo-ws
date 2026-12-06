/* Control section: mode radios, pump toggle, per-valve open/close, run state. */

let controlLoad = 0;
let stopControlLive = () => {};

function leaveControl() {
  ++controlLoad;
  stopControlLive();
  stopControlLive = () => {};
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
  let receivedAt = null, expiry = null, lastSnapshot = state.snapshot, aborting = false;
  let readGeneration = 0, readController = null, disposed = false;
  function invalidateRead() {
    ++readGeneration;
    readable = false;
    receivedAt = null;
    clearTimeout(expiry);
    if (readController) { readController.abort(); readController = null; pending = false; }
  }
  const freshRead = () => readable && !aborting && snapshotFresh() && receivedAt !== null &&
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
  button("control_owner_abort", async () => {
    aborting = true;
    invalidateRead();
    update();
    try {
      await postJson("/operations/abort", {});
      feedback.textContent = t("control_owner_abort_pending");
    } catch (e) { feedback.textContent = reason(e); }
    aborting = false;
    update();
  });
  const operations = document.createElement("a");
  operations.href = "#watering";
  operations.textContent = t("control_owner_operations");
  card.appendChild(operations);
  const refresh = button("control_owner_read", () => read());
  const close = button("control_owner_close", () => deliberate(true));
  const open = button("control_owner_open", () => deliberate(false));
  const recover = button("control_owner_recover", () => deliberate(false, true));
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
    if (pending || aborting || disposed) return;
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
  function deliberate(isClose, isRecovery = false) {
    if (disposed) return;
    update();
    if ((isRecovery ? recover : isClose ? close : open).disabled) return;
    choosing = true;
    update();
    const revision = owner.revision;
    const token = run.run_token_highwater, highwater = run.operation_id_highwater;
    const dialog = document.createElement("dialog");
    dialog.setAttribute("role", "dialog");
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
    choice.addEventListener("change", () => { confirm.disabled = isClose ? !["true", "false"].includes(choice.value) : choice.checked !== true; });
    const dismiss = () => { if (dialog.close) dialog.close(); dialog.remove(); choosing = false; update(); };
    dialog.addEventListener("cancel", () => { choosing = false; update(); });
    const cancel = document.createElement("button");
    cancel.type = "button";
    cancel.textContent = t("control_owner_cancel");
    cancel.addEventListener("click", dismiss);
    confirm.addEventListener("click", async () => {
      update();
      if (disposed || confirm.disabled || pending || !readable || owner.revision !== revision) return;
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
      finally { pending = false; await read(); }
    });
    dialog.appendChild(confirm);
    dialog.appendChild(cancel);
    card.appendChild(dialog);
    // Non-modal: global ABORT must remain accessible during a deliberate choice.
    if (dialog.show) dialog.show();
    else dialog.setAttribute("open", "");
  }
  const unsubscribe = subscribe(() => {
    if (!snapshotFresh()) { invalidateRead(); update(); }
    else if (state.snapshot !== lastSnapshot) {
      lastSnapshot = state.snapshot;
      if (!choosing && !pending) read();
    }
  });
  stopControlLive = () => { disposed = true; invalidateRead(); update(); unsubscribe(); };
  update();
  if (initialOwner) read();
}

function renderControl(el, control, wateringStatus, network) {
  el.innerHTML = "";
  // No authoritative bounded raw-output capability exists; never substitute a client timer.
  const notice = document.createElement("p");
  notice.textContent = "Raw output starts, mode changes and pump selection are unavailable: the legacy API does not enforce bounded owner-controlled operation. Use the Watering page for supported bounded operations. Stop requests are not confirmation of physical shutdown.";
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
