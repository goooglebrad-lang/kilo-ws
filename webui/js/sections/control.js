/* Control section: mode radios, pump toggle, per-valve open/close. */

async function loadControl() {
  try {
    const [control, maintenance] = await Promise.all([
      getJson("/control"),
      getJson("/maintenance"),
    ]);
    setState({ control: control, maintenance: maintenance });
    renderControl(document.getElementById("control-content"), control, maintenance);
  } catch (e) {
    const el = document.getElementById("control-content");
    el.innerHTML = "";
    el.appendChild(errorText(e));
  }
}

function renderControl(el, control, maintenance) {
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

  const maintCard = document.createElement("div");
  renderMaintenance(maintCard, maintenance);
  el.appendChild(maintCard);
}

function renderMaintenance(el, maintenance) {
  el.className = "config-card";
  const title = document.createElement("h3");
  title.textContent = t("maintenance_title");
  el.appendChild(title);

  if (!maintenance) {
    const p = document.createElement("p");
    p.textContent = t("status_unavailable");
    el.appendChild(p);
    return;
  }

  const state = document.createElement("p");
  state.textContent = t("maintenance_available") + ": "
    + (maintenance.available_ul / 1000) + " ml";
  el.appendChild(state);

  const volume = document.createElement("label");
  volume.className = "field";
  const span = document.createElement("span");
  span.textContent = t("maintenance_volume");
  const input = document.createElement("input");
  input.type = "number";
  input.value = "1000";
  volume.appendChild(span);
  volume.appendChild(input);
  volume.input = input;
  el.appendChild(volume);

  const actions = document.createElement("div");
  actions.className = "debug-actions";
  for (const op of ["fill", "blowout", "load"]) {
    const btn = document.createElement("button");
    btn.type = "button";
    btn.textContent = t("maintenance_" + op);
    btn.addEventListener("click", () => {
      postJson("/maintenance/" + op, { volume_ml: parseInt(input.value, 10) })
        .then(loadControl).catch(report);
    });
    actions.appendChild(btn);
  }
  el.appendChild(actions);
}
