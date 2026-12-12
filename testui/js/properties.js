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

function gateNotice(main) {
  if (fixtureWritable()) return;
  const reason = typeof fixtureGateReason === "function"
    ? fixtureGateReason()
    : "simulator fixture data is stale or disconnected";
  const p = document.createElement("p");
  p.className = "gate-note";
  p.textContent = "Mutation controls disabled: " + reason;
  main.appendChild(p);
}

function heading(main, text) {
  const h3 = document.createElement("h3");
  h3.textContent = text;
  main.appendChild(h3);
}

const PROVENANCE_SOURCES = Object.freeze({
  model: "synthetic/model",
  synthetic: "synthetic/model",
  simulated: "synthetic/model",
  injected: "synthetic/model",
  captured: "captured/measured",
  measured: "captured/measured",
  sampled: "captured/measured",
  observed: "captured/measured",
});
const PROVENANCE_QUALITIES = new Set([
  "good", "valid", "stale", "unavailable", "unknown", "invalid", "suspect", "degraded",
]);
const EDIT_INPUT_PROVENANCE = "editable fixture input (synthetic; not measured)";
const MODEL_PROJECTION_PROVENANCE =
  "source: synthetic/model \u00b7 quality: unknown (not supplied) \u00b7 model-only fixture projection, not a measurement";

function provenanceParts(record, key) {
  let kind = null, quality = null;
  const take = (value) => {
    if (value == null) return;
    if (typeof value === "string") {
      const text = value.trim().toLowerCase();
      if (Object.hasOwn(PROVENANCE_SOURCES, text)) {
        if (kind == null) kind = text;
      } else if (PROVENANCE_QUALITIES.has(text)) {
        if (quality == null) quality = text;
      } else if (kind == null) {
        kind = "unrecognized";
      }
      return;
    }
    if (typeof value === "object") {
      const source = value.source !== undefined ? value.source : (value.kind !== undefined ? value.kind : value.provenance);
      const level = value.quality !== undefined ? value.quality : value.status;
      if (typeof source === "string" && kind == null) kind = source.trim().toLowerCase();
      if (typeof level === "string" && quality == null) quality = level.trim().toLowerCase();
    }
  };
  if (record && typeof record === "object") {
    if (record.provenance && typeof record.provenance === "object") take(record.provenance[key]);
    if (record.quality && typeof record.quality === "object") take(record.quality[key]);
    take(record[key + "_provenance"]);
    take(record[key + "_source"]);
    take(record[key + "_quality"]);
  }
  return { kind, quality };
}

function provenanceText(record, key) {
  const { kind, quality } = provenanceParts(record, key);
  const mapped = kind != null && Object.hasOwn(PROVENANCE_SOURCES, kind) ? PROVENANCE_SOURCES[kind] : null;
  const source = kind == null ? "unknown (not supplied)" :
    kind === "unrecognized" ? "unknown (unrecognized)" :
    kind === "unknown" ? "unknown (supplied)" :
    mapped || "unknown (unrecognized)";
  const level = quality == null ? "unknown (not supplied)" :
    PROVENANCE_QUALITIES.has(quality) ? quality : "unknown (unrecognized)";
  return "source: " + source + " \u00b7 quality: " + level;
}

function fieldRow(main, labelText, control, provenance) {
  const div = document.createElement("div");
  div.className = "field";
  const label = document.createElement("label");
  label.appendChild(document.createTextNode(labelText + " "));
  label.appendChild(control);
  const source = document.createElement("span");
  source.className = "provenance";
  source.textContent = provenance || EDIT_INPUT_PROVENANCE;
  label.appendChild(source);
  control.disabled = !fixtureWritable();
  // Remember only intrinsic restrictions, not the temporary connection gate.
  if (control.disabled) fixtureDisabled.set(control, false);
  div.appendChild(label);
  main.appendChild(div);
  return div;
}

function readonlyField(main, labelText, text, provenance) {
  const div = document.createElement("div");
  div.className = "field";
  const span = document.createElement("span");
  span.className = "readonly";
  span.textContent = labelText + ": " + text;
  if (provenance) {
    const source = document.createElement("span");
    source.className = "provenance";
    source.textContent = " \u00b7 " + provenance;
    span.appendChild(source);
  }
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
    fieldRow(main, names[key], cb, "fault injection (synthetic; not a controller diagnosis)");
  }
}

function renderWc(main, wc) {
  heading(main, "WC \u2014 Irrigation Controller");
  readonlyField(main, "Irrigation status", wc.irrigation_active ? "Active" : "Inactive",
    provenanceText(wc, "irrigation_active"));
  readonlyField(main, "Serial", wc.serial, "identity (read-only)");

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

  heading(main, "Fixture schedule (read-only; not effective product configuration)");
  readonlyField(main, "Start (min)", wc.schedule.start_min, provenanceText(wc.schedule, "start_min"));
  readonlyField(main, "Duration (min)", wc.schedule.duration_min, provenanceText(wc.schedule, "duration_min"));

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
  readonlyField(main, "Serial", pc.serial, "identity (read-only)");

  const addr = numberInput(pc.address, { min: 1 });
  fieldRow(main, "Network address", addr);
  addr.addEventListener("change", () => mutate("/topology/pc", { pc: pc.id, address: +addr.value }));

  heading(main, "Fixture actuation / target (read-only; use product UI/API)");
  readonlyField(main, "Fixture pump state (not controller feedback)", pc.pump_on ? "On" : "Off",
    MODEL_PROJECTION_PROVENANCE);
  readonlyField(main, "Fixture pressure target (Pa; not measured pressure)", pc.pressure_pa,
    MODEL_PROJECTION_PROVENANCE);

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

  readonlyField(main, "Fixture valve state (read-only; not physical position)",
    line.valve_open ? "Open" : "Closed", MODEL_PROJECTION_PROVENANCE);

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
  readonlyField(main, "Serial", vc.serial, "identity (read-only)");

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

  readonlyField(main, "Model-only hydraulic pressure (Pa)", vc.pressure_pa,
    "source: synthetic/model \u00b7 quality: unknown (not supplied) \u00b7 model-only, not a sensor reading");
  readonlyField(main, "Model-only pressure validity", vc.pressure_valid ? "yes" : "no",
    "source: synthetic/model \u00b7 model-only validity, not a hardware sensor reading");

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
  gateNotice(main);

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
