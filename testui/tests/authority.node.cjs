const { test } = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");

class Element {
  constructor(tag) { this.tag = tag; this.children = []; this.listeners = {}; this.ownText = ""; }
  appendChild(child) { this.children.push(child); return child; }
  addEventListener(event, callback) { this.listeners[event] = callback; }
  set textContent(value) { this.ownText = String(value); this.children = []; }
  get textContent() { return this.ownText + this.children.map(child => child.textContent).join("\n"); }
}

function harness() {
  const main = new Element("main"), calls = [];
  const context = vm.createContext({
    document: { createElement: tag => new Element(tag), createTextNode: text => {
      const node = new Element("text"); node.textContent = text; return node;
    } },
    postJson: async (route, body) => { calls.push({ route, body }); },
    refresh: async () => {}, setStatus: () => {}, report: error => { throw error; }, main,
    fixtureWritable: () => true, fixtureDisabled: new WeakMap(),
  });
  vm.runInContext(fs.readFileSync(path.join(__dirname, "..", "js", "properties.js"), "utf8"), context);
  const nodes = (tag, root = main) => [
    ...(root.tag === tag ? [root] : []), ...root.children.flatMap(child => nodes(tag, child)),
  ];
  return { main, calls, context, nodes, render: code => vm.runInContext(code, context) };
}

test("workbench identifies simulation and the separate product command authority", () => {
  const html = fs.readFileSync(path.join(__dirname, "..", "index.html"), "utf8");
  assert.match(html, /<h1>SIMULATOR \/ NOT REAL HARDWARE<\/h1>/);
  assert.match(html, /pump\/valve commands belong to the product UI\/API/);
  assert.match(html, /not\s+controller acceptance, hardware feedback or watering permission/);
});

test("WC fixture schedule is read-only while tank world input remains editable", async () => {
  const h = harness();
  h.render(`renderWc(main, { serial: "WC-1", irrigation_active: false,
    datetime: { y: 2026, mo: 12, d: 6, h: 12, mi: 0, s: 0 },
    schedule: { start_min: 720, duration_min: 15 },
    tank_water_ml: 1000, tank_capacity_ml: 2000, faults: {} })`);
  assert.match(h.main.textContent, /Fixture schedule \(read-only; not effective product configuration\)/);
  assert.match(h.main.textContent, /Start \(min\): 720/);
  assert.match(h.main.textContent, /Duration \(min\): 15/);
  assert.equal(h.nodes("input").length, 12, "six clock, two tank and four fault inputs only");
  assert.equal(h.calls.length, 0, "rendering is non-mutating");
  const water = h.nodes("input")[6];
  water.value = "900";
  await water.listeners.change();
  assert.equal(h.calls.length, 1);
  assert.equal(h.calls[0].route, "/topology/wc");
  assert.equal(JSON.stringify(h.calls[0].body), '{"tank_water_ml":900}');
});

test("PC pump and pressure target have no editor; supported fault inputs still post", async () => {
  const h = harness();
  h.render('renderPc(main, { id: 7, serial: "PC-7", address: 2, pump_on: true, pressure_pa: 120000, faults: {} })');
  assert.match(h.main.textContent, /Fixture pump state \(not controller feedback\): On/);
  assert.match(h.main.textContent, /Fixture pressure target \(Pa; not measured pressure\): 120000/);
  assert.equal(h.nodes("input").length, 7, "one address and six fault inputs only");
  assert.equal(h.calls.length, 0);
  const leak = h.nodes("input")[1];
  leak.checked = true;
  await leak.listeners.change();
  assert.equal(h.calls[0].route, "/topology/pc");
  assert.equal(h.calls[0].body.pc, 7);
  assert.equal(h.calls[0].body.faults.leak, true);
  assert.equal(Object.hasOwn(h.calls[0].body, "pump_on"), false);
  assert.equal(Object.hasOwn(h.calls[0].body, "pressure_pa"), false);
});

test("line valve projection is read-only; line break remains a model input", async () => {
  const h = harness();
  h.render('renderLine(main, 7, { id: 3, valve_open: false, fault_break: false })');
  assert.match(h.main.textContent, /Fixture valve state \(read-only; not physical position\): Closed/);
  assert.match(h.main.textContent, /model truth, not a product measurement/);
  assert.equal(h.nodes("input").length, 1, "only the line-break injection is editable");
  assert.equal(h.calls.length, 0);
  const lineBreak = h.nodes("input")[0];
  lineBreak.checked = true;
  await lineBreak.listeners.change();
  assert.equal(h.calls[0].route, "/topology/line");
  assert.equal(JSON.stringify(h.calls[0].body), '{"pc":7,"line":3,"fault_break":true}');
});

test("new property editors are disabled when simulator fixture data is unavailable", () => {
  const h = harness();
  h.context.fixtureWritable = () => false;
  h.render('renderVc(main, 7, 3, { id: 1, serial: "VC-1", address: 1, faults: {} })');
  assert.ok(h.nodes("input").length > 0);
  assert.ok(h.nodes("input").every(input => input.disabled));
  assert.equal(h.calls.length, 0);
});
