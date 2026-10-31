/* Control section: mode radios, pump toggle, per-valve open/close, run state. */

async function loadControl() {
  try {
    const [control, wateringStatus, network] = await Promise.all([
      getJson("/control"),
      getJson("/watering/status"),
      getJson("/network"),
    ]);
    setState({ control: control, wateringStatus: wateringStatus, network: network });
    renderControl(document.getElementById("control-content"), control, wateringStatus, network);
  } catch (e) {
    const el = document.getElementById("control-content");
    el.innerHTML = "";
    el.appendChild(errorText(e));
  }
}

function renderControl(el, control, wateringStatus, network) {
  el.innerHTML = "";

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
    input.addEventListener("change", () => {
      postJson("/control/mode", { mode: m }).then(loadControl).catch(report);
    });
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
  const pumpInput = document.createElement("input");
  pumpInput.type = "checkbox";
  pumpInput.checked = control.pump && control.pump.running;
  pumpInput.addEventListener("change", () => {
    postJson("/control/pump", { run: pumpInput.checked }).then(loadControl).catch(report);
  });
  const pumpSpan = document.createElement("span");
  pumpSpan.textContent = t("control_pump_running");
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
    btn.textContent = v.open ? t("control_close") : t("control_open");
    btn.disabled = v.available === false;
    btn.addEventListener("click", () => {
      postJson("/control/valves", { id: v.id, open: !v.open })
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
  sel.addEventListener("change", () => {
    postJson("/control/pump/select", { pump: sel.options[sel.selectedIndex].textContent.toLowerCase() })
      .then(loadControl).catch(report);
  });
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
    btn.addEventListener("click", () => {
      postJson("/control/power", { line: line, on: true }).then(loadControl).catch(report);
    });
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
