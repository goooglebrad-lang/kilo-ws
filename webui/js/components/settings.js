/* ControllerSettings: diagnostic-mode toggle + tolerance/alarm/timing fields. */

function renderSettings(el, settings, onSave) {
  el.innerHTML = "";
  const card = document.createElement("div");
  card.className = "config-card";

  const head = document.createElement("div");
  head.className = "card-head";
  const title = document.createElement("h3");
  title.textContent = t("config_settings");
  head.appendChild(title);
  card.appendChild(head);

  if (!settings) {
    const p = document.createElement("p");
    p.textContent = t("status_unavailable");
    card.appendChild(p);
    el.appendChild(card);
    return;
  }

  const diag = document.createElement("label");
  diag.className = "field";
  const diagInput = document.createElement("input");
  diagInput.type = "checkbox";
  diagInput.checked = !!settings.diagnostic_mode;
  const diagSpan = document.createElement("span");
  diagSpan.textContent = t("config_diagnostic_mode");
  diag.appendChild(diagInput);
  diag.appendChild(diagSpan);
  card.appendChild(diag);

  const fields = [
    ["battery_alarm_pct", t("config_battery_alarm")],
    ["battery_warn_pct", t("config_battery_warn")],
    ["pressure_tolerance_pct", t("config_pressure_tolerance")],
    ["pressure_alarm_pct", t("config_pressure_alarm")],
    ["flow_tolerance_pct", t("config_flow_tolerance")],
    ["temp_tolerance_mc", t("config_temp_tolerance")],
    ["poll_period_ms", t("config_poll_period")],
    ["timeout_ms", t("config_timeout")],
    ["retry_delay_ms", t("config_retry_delay")],
  ];
  const inputs = {};
  for (const [key, label] of fields) {
    const row = document.createElement("label");
    row.className = "field";
    const span = document.createElement("span");
    span.textContent = label;
    const input = document.createElement("input");
    input.type = "number";
    input.required = true;
    input.min = "0";
    input.max = key.endsWith("_pct") ? "100" : "2147483647";
    input.step = "1";
    input.value = settings[key] != null ? settings[key] : "";
    row.appendChild(span);
    row.appendChild(input);
    row.input = input;
    inputs[key] = input;
    card.appendChild(row);
  }

  const save = document.createElement("button");
  save.type = "button";
  save.className = "primary";
  save.setAttribute("data-config-save", "settings");
  save.disabled = settings.write_fenced === true || (typeof configurationSaveFenced === "function" && configurationSaveFenced("settings"));
  if (settings.write_fenced === true) save.setAttribute("data-service-fenced", "true");
  save.textContent = t("config_save");
  save.addEventListener("click", () => {
    const patch = { diagnostic_mode: diagInput.checked };
    for (const [key] of fields) {
      const input = inputs[key];
      const value = Number(input.value);
      if (!input.value.trim() || !Number.isSafeInteger(value) || !input.checkValidity()) {
        input.reportValidity();
        return;
      }
      patch[key] = value;
    }
    onSave(patch);
  });
  card.appendChild(save);

  el.appendChild(card);
}
