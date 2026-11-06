/* ZoneConfig: per-zone irrigation cards (D9/D10/D12) + topology editing (D4). */

window.renderZoneConfig = (function () {
function renderZoneConfig(el, zonesData, onSaveZone, onEditZone) {
  el.innerHTML = "";
  const card = document.createElement("div");
  card.className = "config-card";

  const head = document.createElement("div");
  head.className = "card-head";
  const title = document.createElement("h3");
  title.textContent = t("watering_zones");
  head.appendChild(title);
  card.appendChild(head);

  const irrigation = (zonesData && zonesData.irrigation) || [];
  if (!irrigation.length) {
    const p = document.createElement("p");
    p.textContent = t("log_no_entries");
    card.appendChild(p);
  }

  const grid = document.createElement("div");
  grid.className = "lane-grid";
  for (const z of irrigation) {
    grid.appendChild(zoneCard(z, onSaveZone));
  }
  card.appendChild(grid);

  card.appendChild(zoneEditor(onEditZone));
  el.appendChild(card);
}

function zoneCard(z, onSave) {
  const lc = document.createElement("div");
  lc.className = "lane-card";

  const name = document.createElement("div");
  name.className = "lane-name";
  name.textContent = z.kind === "vc"
    ? "VC " + z.vc_serial
    : t("zone_line") + " #" + z.line_id;
  lc.appendChild(name);

  /* Mode selector. */
  const modeSel = document.createElement("select");
  modeSel.setAttribute("aria-label", t("zone_mode"));
  for (const [val, label] of [["volume", t("config_portion")], ["moisture", t("config_maintenance")]]) {
    const opt = document.createElement("option");
    opt.value = val;
    opt.textContent = label;
    modeSel.appendChild(opt);
  }
  modeSel.value = z.irrigation_mode === "moisture" ? "moisture" : "volume";
  lc.appendChild(modeSel);

  const vol = numberField(t("zone_volume_ml"), z.volume_ml, 1, 2147483647);
  const target = numberField(t("zone_target_moisture"), z.target_moisture_pct, 0, 100);
  const maxdur = numberField(t("zone_max_duration"), z.max_duration_s, 1, 2147483647);
  lc.appendChild(vol);
  lc.appendChild(target);
  lc.appendChild(maxdur);

  /* Schedule. */
  const s = z.schedule || {};
  const periodSel = document.createElement("select");
  periodSel.setAttribute("aria-label", t("zone_period"));
  for (const p of ["morning", "day", "evening", "night", "allday", "specific"]) {
    const opt = document.createElement("option");
    opt.value = p;
    opt.textContent = p;
    periodSel.appendChild(opt);
  }
  periodSel.value = s.period || "night";
  lc.appendChild(periodSel);

  const start = timeField(t("config_start_time"), s.start_time || "18:05");
  const wd = numberField(t("zone_weekday_mask"), s.weekday_mask != null ? s.weekday_mask : 127, 0, 127);
  const days = numberField(t("zone_interval_days"), s.interval_days != null ? s.interval_days : 1, 1, 255);
  lc.appendChild(start);
  lc.appendChild(wd);
  lc.appendChild(days);

  const save = document.createElement("button");
  save.type = "button";
  save.className = "primary";
  save.textContent = t("config_save");
  save.addEventListener("click", () => {
    if (![vol, target, maxdur, wd, days].every(validNumber)) return;
    if (!start.input.value) {
      start.input.reportValidity();
      return;
    }
    const patch = {
      kind: z.kind,
      irrigation_mode: modeSel.value,
      volume_ml: Number(vol.input.value),
      target_moisture_pct: Number(target.input.value),
      max_duration_s: Number(maxdur.input.value),
      schedule: {
        period: periodSel.value,
        start_time: start.input.value,
        weekday_mask: Number(wd.input.value),
        interval_days: Number(days.input.value),
        interval_basis: s.interval_basis != null ? s.interval_basis : "week",
      },
    };
    if (z.kind === "vc") {
      patch.vc_serial = z.vc_serial;
    } else {
      patch.pc_id = z.pc_id;
      patch.line_id = z.line_id;
    }
    onSave(patch);
  });
  lc.appendChild(save);

  return lc;
}

function zoneEditor(onEdit) {
  const box = document.createElement("div");
  box.className = "zone-editor";

  const pc = numberField(t("zone_pc"), 1, 0, 255);
  const line = numberField(t("zone_line"), 1, 0, 255);
  const vc = numberField(t("zone_vc"), 1, 0, 255);
  const serial = textField(t("zone_new_serial"), "VC-9999");
  box.appendChild(pc);
  box.appendChild(line);
  box.appendChild(vc);
  box.appendChild(serial);

  const actions = document.createElement("div");
  actions.className = "debug-actions";
  const mk = (label, fn) => {
    const b = document.createElement("button");
    b.type = "button";
    b.textContent = label;
    b.addEventListener("click", fn);
    actions.appendChild(b);
  };
  const edit = (op, needsVc, needsSerial) => {
    if (![pc, line, ...(needsVc ? [vc] : [])].every(validNumber)) return;
    const body = { pc: Number(pc.input.value), line: Number(line.input.value) };
    if (needsVc) body.vc = Number(vc.input.value);
    if (needsSerial) body.serial = serial.input.value;
    onEdit(op, body);
  };
  mk(t("zone_add_vc"), () => edit("add", false, false));
  mk(t("zone_remove_vc"), () => edit("remove", true, false));
  mk(t("zone_replace_vc"), () => edit("replace", true, true));
  mk(t("zone_reassign_vc"), () => edit("reassign", false, true));
  box.appendChild(actions);
  return box;
}

function validNumber(row) {
  const input = row.input;
  if (!input.value.trim() || !Number.isSafeInteger(Number(input.value)) || !input.checkValidity()) {
    input.reportValidity();
    return false;
  }
  return true;
}

function numberField(labelText, value, min, max) {
  const lab = document.createElement("label");
  lab.className = "field";
  const span = document.createElement("span");
  span.textContent = labelText;
  const input = document.createElement("input");
  input.type = "number";
  input.required = true;
  input.min = String(min);
  input.max = String(max);
  input.step = "1";
  input.value = value == null ? "" : String(value);
  lab.appendChild(span);
  lab.appendChild(input);
  lab.input = input;
  return lab;
}

function timeField(labelText, value) {
  const lab = document.createElement("label");
  lab.className = "field";
  const span = document.createElement("span");
  span.textContent = labelText;
  const input = document.createElement("input");
  input.type = "time";
  input.required = true;
  input.value = value || "00:00";
  lab.appendChild(span);
  lab.appendChild(input);
  lab.input = input;
  return lab;
}

function textField(labelText, value) {
  const lab = document.createElement("label");
  lab.className = "field";
  const span = document.createElement("span");
  span.textContent = labelText;
  const input = document.createElement("input");
  input.type = "text";
  input.value = value || "";
  lab.appendChild(span);
  lab.appendChild(input);
  lab.input = input;
  return lab;
}
return renderZoneConfig;
})();
