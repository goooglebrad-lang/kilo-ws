/* Properties panel (right side): per-object forms + mutation wiring. */

function findPc(id) {
  return (store.topology && store.topology.pcs || []).find((p) => p.id === id);
}

function findLine(pcId, lineId) {
  const pc = findPc(pcId);
  return pc && (pc.lines || []).find((l) => l.id === lineId);
}

function findVc(pcId, lineId, vcId) {
  const line = findLine(pcId, lineId);
  return line && (line.vcs || []).find((v) => v.id === vcId);
}

function mutate(path, body) {
  return postJson(path, body)
    .then(() => refresh())
    .catch((e) => {
      setStatus("mutation failed: " + e.message);
      report(e);
    });
}

function clearPanel() {
  const main = document.getElementById("properties");
  const h2 = document.getElementById("h-properties");
  while (main.firstChild) {
    main.removeChild(main.firstChild);
  }
  main.appendChild(h2);
}

function placeholder(main, text) {
  const p = document.createElement("p");
  p.className = "placeholder";
  p.textContent = text;
  main.appendChild(p);
}

function heading(main, text) {
  const h3 = document.createElement("h3");
  h3.textContent = text;
  main.appendChild(h3);
}

function fieldRow(main, labelText, control) {
  const div = document.createElement("div");
  div.className = "field";
  const label = document.createElement("label");
  label.appendChild(document.createTextNode(labelText + " "));
  label.appendChild(control);
  div.appendChild(label);
  main.appendChild(div);
  return div;
}

function readonlyField(main, labelText, text) {
  const div = document.createElement("div");
  div.className = "field";
  const span = document.createElement("span");
  span.className = "readonly";
  span.textContent = labelText + ": " + text;
  div.appendChild(span);
  main.appendChild(div);
}

function numberInput(value, opts) {
  const i = document.createElement("input");
  i.type = "number";
  i.value = value;
  if (opts.min != null) i.min = opts.min;
  if (opts.max != null) i.max = opts.max;
  if (opts.step != null) i.step = opts.step;
  return i;
}

function checkbox(value) {
  const c = document.createElement("input");
  c.type = "checkbox";
  c.checked = !!value;
  return c;
}

function faultGroup(main, path, base, faults, names) {
  const boxes = {};
  for (const key of Object.keys(names)) {
    const cb = checkbox(faults[key]);
    boxes[key] = cb;
    cb.addEventListener("change", () => {
      const full = {};
      for (const k of Object.keys(names)) {
        full[k] = boxes[k].checked;
      }
      mutate(path, Object.assign({}, base, { faults: full }));
    });
    fieldRow(main, names[key], cb);
  }
}

function renderWc(main, wc) {
  heading(main, "WC \u2014 Irrigation Controller");
  readonlyField(main, "Irrigation status", wc.irrigation_active ? "Active" : "Inactive");
  readonlyField(main, "Serial", wc.serial);

  heading(main, "Date / time");
  const dt = wc.datetime;
  const y = numberInput(dt.y, { min: 2000, max: 2100 });
  const mo = numberInput(dt.mo, { min: 1, max: 12 });
  const d = numberInput(dt.d, { min: 1, max: 31 });
  const h = numberInput(dt.h, { min: 0, max: 23 });
  const mi = numberInput(dt.mi, { min: 0, max: 59 });
  const s = numberInput(dt.s, { min: 0, max: 59 });
  fieldRow(main, "Year", y);
  fieldRow(main, "Month", mo);
  fieldRow(main, "Day", d);
  fieldRow(main, "Hour", h);
  fieldRow(main, "Minute", mi);
  fieldRow(main, "Second", s);
  const commitDate = () => mutate("/topology/wc", {
    datetime: {
      y: +y.value, mo: +mo.value, d: +d.value,
      h: +h.value, mi: +mi.value, s: +s.value,
    },
  });
  [y, mo, d, h, mi, s].forEach((el) => el.addEventListener("change", commitDate));

  heading(main, "Schedule");
  const start = numberInput(wc.schedule.start_min, { min: 0, max: 1439 });
  const duration = numberInput(wc.schedule.duration_min, { min: 0, max: 1440 });
  fieldRow(main, "Start (min)", start);
  fieldRow(main, "Duration (min)", duration);
  const commitSchedule = () => mutate("/topology/wc", {
    schedule: { start_min: +start.value, duration_min: +duration.value },
  });
  start.addEventListener("change", commitSchedule);
  duration.addEventListener("change", commitSchedule);

  heading(main, "Tank");
  const water = numberInput(wc.tank_water_ml, { min: 0 });
  const capacity = numberInput(wc.tank_capacity_ml, { min: 0 });
  fieldRow(main, "Water (ml)", water);
  fieldRow(main, "Capacity (ml)", capacity);
  water.addEventListener("change", () => mutate("/topology/wc", { tank_water_ml: +water.value }));
  capacity.addEventListener("change", () => mutate("/topology/wc", { tank_capacity_ml: +capacity.value }));

  heading(main, "Peripheral faults");
  faultGroup(main, "/topology/wc", {}, wc.faults, {
    rs485: "RS-485 channel",
    config_flash: "Config flash",
    oled: "OLED",
    buzzer: "Buzzer",
  });
}

function renderPc(main, pc) {
  heading(main, "PC \u2014 Pump Controller");
  readonlyField(main, "Serial", pc.serial);

  const addr = numberInput(pc.address, { min: 1 });
  fieldRow(main, "Network address", addr);
  addr.addEventListener("change", () => mutate("/topology/pc", { pc: pc.id, address: +addr.value }));

  const pump = checkbox(pc.pump_on);
  fieldRow(main, "Pump on", pump);
  pump.addEventListener("change", () => mutate("/topology/pc", { pc: pc.id, pump_on: pump.checked }));

  const press = numberInput(pc.pressure_pa, { min: 0 });
  fieldRow(main, "Pressure setpoint (Pa)", press);
  press.addEventListener("change", () => mutate("/topology/pc", { pc: pc.id, pressure_pa: +press.value }));

  heading(main, "Faults");
  faultGroup(main, "/topology/pc", { pc: pc.id }, pc.faults, {
    leak: "Leak",
    config_storage: "Config storage",
    pump: "Pump",
    valve: "Valve",
    water_meter: "Water meter",
    rs485: "RS-485 channel",
  });
}

function renderLine(main, pcId, line) {
  heading(main, "Line " + line.id);

  const vo = checkbox(line.valve_open);
  fieldRow(main, "Valve open", vo);
  vo.addEventListener("change", () => mutate("/topology/line", {
    pc: pcId, line: line.id, valve_open: vo.checked,
  }));

  const brk = checkbox(line.fault_break);
  fieldRow(main, "Line break", brk);
  brk.addEventListener("change", () => mutate("/topology/line", {
    pc: pcId, line: line.id, fault_break: brk.checked,
  }));

  const note = document.createElement("p");
  note.className = "note";
  note.textContent = "A broken line removes model hydraulic pressure downstream. Fixed VCs have no pressure sensor; this is model truth, not a product measurement.";
  main.appendChild(note);
}

function renderVc(main, pcId, lineId, vc) {
  heading(main, "VC \u2014 Valve Controller");
  readonlyField(main, "Serial", vc.serial);

  const addr = numberInput(vc.address, { min: 1 });
  fieldRow(main, "Network address", addr);
  addr.addEventListener("change", () => mutate("/topology/vc", {
    pc: pcId, line: lineId, vc: vc.id, address: +addr.value,
  }));

  const light = numberInput(vc.light_lux, { min: 0 });
  fieldRow(main, "Light (lux)", light);
  light.addEventListener("change", () => mutate("/topology/vc", {
    pc: pcId, line: lineId, vc: vc.id, light_lux: +light.value,
  }));

  const temp = numberInput(vc.temp_mc, {});
  fieldRow(main, "Temperature (milli-\u00b0C)", temp);
  temp.addEventListener("change", () => mutate("/topology/vc", {
    pc: pcId, line: lineId, vc: vc.id, temp_mc: +temp.value,
  }));

  const moist = numberInput(vc.moisture_pct, { min: 0, max: 100 });
  fieldRow(main, "Moisture (%)", moist);
  moist.addEventListener("change", () => mutate("/topology/vc", {
    pc: pcId, line: lineId, vc: vc.id, moisture_pct: +moist.value,
  }));

  readonlyField(main, "Model-only hydraulic pressure (Pa)", vc.pressure_pa);
  readonlyField(main, "Model-only pressure validity", vc.pressure_valid ? "yes" : "no");

  heading(main, "Faults");
  faultGroup(main, "/topology/vc", { pc: pcId, line: lineId, vc: vc.id }, vc.faults, {
    valve: "Valve",
    pressure_sensor: "Model-only pressure fault (no installed VC sensor)",
    temp: "Temperature",
    light: "Light",
  });
}

function renderProperties() {
  clearPanel();
  const main = document.getElementById("properties");

  if (!store.selection || !store.topology) {
    placeholder(main, "Select a device to view its properties.");
    return;
  }

  const desc = store.selection;
  if (desc.kind === "wc") {
    renderWc(main, store.topology.wc);
  } else if (desc.kind === "pc") {
    const pc = findPc(desc.pc);
    if (!pc) {
      placeholder(main, "PC not found.");
      return;
    }
    renderPc(main, pc);
  } else if (desc.kind === "line") {
    const line = findLine(desc.pc, desc.line);
    if (!line) {
      placeholder(main, "Line not found.");
      return;
    }
    renderLine(main, desc.pc, line);
  } else {
    const vc = findVc(desc.pc, desc.line, desc.vc);
    if (!vc) {
      placeholder(main, "VC not found.");
      return;
    }
    renderVc(main, desc.pc, desc.line, vc);
  }
}
