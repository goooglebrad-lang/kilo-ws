/* Per-VC configuration card (calibration + thresholds), keyed by serial. */

function renderVcConfig(el, zones, vcConfig, save) {
  el.className = "config-card";
  const title = document.createElement("h3");
  title.textContent = t("config_vc_config");
  el.appendChild(title);

  const bySerial = {};
  for (const c of (vcConfig && vcConfig.vcs) || []) {
    bySerial[c.serial] = c;
  }

  const serials = [];
  for (const z of zones || []) {
    for (const vc of z.vcs || []) {
      serials.push(vc.serial);
    }
  }

  if (!serials.length) {
    const p = document.createElement("p");
    p.textContent = t("log_no_entries");
    el.appendChild(p);
    return;
  }

  for (const serial of serials) {
    const cfg = bySerial[serial] || {
      serial, tolerance_pct: 10, alarm_pct: 20, calib_gain: 1000, calib_offset: 0,
    };

    const card = document.createElement("div");
    card.className = "lane-card";
    const name = document.createElement("div");
    name.className = "lane-name";
    name.textContent = "VC " + serial;
    card.appendChild(name);

    const tol = vcNumberField(t("config_tolerance_pct"), cfg.tolerance_pct);
    const alarm = vcNumberField(t("config_alarm_pct"), cfg.alarm_pct);
    const gain = vcNumberField(t("config_calib_gain"), cfg.calib_gain);
    const offset = vcNumberField(t("config_calib_offset"), cfg.calib_offset);

    const saveBtn = document.createElement("button");
    saveBtn.className = "primary";
    saveBtn.setAttribute("data-config-save", "vc");
    saveBtn.disabled = typeof configurationSaveFenced === "function" && configurationSaveFenced("vc");
    saveBtn.textContent = t("config_save");
    saveBtn.addEventListener("click", () => {
      save({
        serial,
        tolerance_pct: parseInt(tol.input.value, 10),
        alarm_pct: parseInt(alarm.input.value, 10),
        calib_gain: parseInt(gain.input.value, 10),
        calib_offset: parseInt(offset.input.value, 10),
      });
    });

    card.appendChild(tol);
    card.appendChild(alarm);
    card.appendChild(gain);
    card.appendChild(offset);
    card.appendChild(saveBtn);
    el.appendChild(card);
  }
}

function vcNumberField(label, value) {
  const wrap = document.createElement("label");
  wrap.className = "field";
  const span = document.createElement("span");
  span.textContent = label;
  const input = document.createElement("input");
  input.type = "number";
  input.value = value;
  wrap.appendChild(span);
  wrap.appendChild(input);
  wrap.input = input;
  return wrap;
}
