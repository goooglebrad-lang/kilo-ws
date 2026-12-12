/* WateringModeSelector: maintenance/portion radios + humidity target + portion
 * amount, with save callback. */

function renderWateringMode(el, watering, onSave) {
  el.innerHTML = "";
  const card = document.createElement("div");
  card.className = "config-card";

  const head = document.createElement("div");
  head.className = "card-head";
  const title = document.createElement("h3");
  title.textContent = t("config_watering_mode");
  const help = helpButton("help_legacy_mode_name");
  attachHelp(help, () => t("help_legacy_mode_text"));
  head.appendChild(title);
  head.appendChild(help);
  card.appendChild(head);

  const fieldset = document.createElement("fieldset");
  fieldset.className = "radio-group";

  const maintenanceRadio = makeRadio("watering-mode", "maintenance",
    t("config_maintenance"), watering.mode === "maintenance");
  const portionRadio = makeRadio("watering-mode", "portion",
    t("config_portion"), watering.mode === "portion");
  fieldset.appendChild(maintenanceRadio);
  fieldset.appendChild(portionRadio);
  card.appendChild(fieldset);

  const humidityRow = labeledNumber(t("config_humidity_target"),
    "humidity-target", watering.humidity_target_pct);
  const portionRow = labeledNumber(t("config_portion_amount"),
    "portion-amount", watering.portion_ml);
  card.appendChild(humidityRow);
  card.appendChild(portionRow);

  const save = document.createElement("button");
  save.type = "button";
  save.className = "primary";
  save.textContent = t("config_save");
  save.addEventListener("click", () => {
    const mode = maintenanceRadio.checked ? "maintenance" : "portion";
    onSave({
      mode: mode,
      humidity_target_pct: parseInt(humidityRow.input.value, 10),
      portion_ml: parseInt(portionRow.input.value, 10),
    });
  });
  card.appendChild(save);

  el.appendChild(card);
}

function makeRadio(name, value, labelText, checked) {
  const wrap = document.createElement("label");
  wrap.className = "radio";
  const input = document.createElement("input");
  input.type = "radio";
  input.name = name;
  input.value = value;
  input.checked = !!checked;
  const span = document.createElement("span");
  span.textContent = labelText;
  wrap.appendChild(input);
  wrap.appendChild(span);
  return wrap;
}

function labeledNumber(labelText, id, value) {
  const row = document.createElement("label");
  row.className = "field";
  const lab = document.createElement("span");
  lab.textContent = labelText;
  const input = document.createElement("input");
  input.type = "number";
  input.id = id;
  input.value = String(value);
  row.appendChild(lab);
  row.appendChild(input);
  row.input = input;
  return row;
}
