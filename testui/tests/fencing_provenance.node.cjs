const { test } = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");

const topology = (revision = "0000000000000000") =>
  ({ revision, physical_sim: true, wc: { datetime: {}, schedule: {}, faults: {} }, pcs: [] });
const response = (data = topology()) => ({ ok: true, json: async () => data });
function deferred() {
  let resolve, reject;
  const promise = new Promise((yes, no) => { resolve = yes; reject = no; });
  return { promise, resolve, reject };
}

class Element {
  constructor(tag) {
    this.tag = tag;
    this.children = [];
    this.listeners = {};
    this.ownText = "";
    this.className = "";
    this.disabled = false;
    this.hidden = false;
    this.value = "";
  }
  appendChild(child) { this.children.push(child); return child; }
  removeChild(child) {
    const index = this.children.indexOf(child);
    if (index >= 0) this.children.splice(index, 1);
    return child;
  }
  addEventListener(event, callback) { (this.listeners[event] ||= []).push(callback); }
  set textContent(value) { this.ownText = String(value); this.children = []; }
  get textContent() { return this.ownText + this.children.map(child => child.textContent).join(""); }
  get firstChild() { return this.children.length ? this.children[0] : null; }
  setAttribute() {}
  contains() { return false; }
}

function propsHarness({ writable = true, reason = "" } = {}) {
  const main = new Element("main"), heading = new Element("h2"), calls = [];
  const elements = new Map([["properties", main], ["h-properties", heading]]);
  const context = vm.createContext({
    document: {
      createElement: tag => new Element(tag),
      createTextNode: text => { const node = new Element("text"); node.ownText = String(text); return node; },
      getElementById: id => elements.get(id),
      querySelectorAll: () => [],
      activeElement: null,
    },
    store: { topology: null, selection: null },
    main,
    postJson: async (route, body) => { calls.push({ route, body }); },
    refresh: async () => {}, setStatus: () => {}, report: error => { throw error; },
    fixtureWritable: () => writable,
    fixtureGateReason: () => reason,
    fixtureDisabled: new WeakMap(),
  });
  vm.runInContext(fs.readFileSync(path.join(__dirname, "..", "js", "properties.js"), "utf8"), context);
  const nodes = (tag, root = main) => [
    ...(root.tag === tag ? [root] : []), ...root.children.flatMap(child => nodes(tag, child)),
  ];
  return { main, calls, context, nodes, render: code => vm.runInContext(code, context) };
}

function fencingHarness() {
  let now = 0;
  const calls = [], timers = new Map(), elements = new Map();
  const ids = ["status-line", "properties", "t-physical", "t-save", "t-load", "c-pause", "c-resume",
    "c-step", "c-reset", "c-speed", "c-speed-x1", "c-speed-x2", "c-speed-x10", "c-speed-x20"];
  for (const id of ids) elements.set(id, {
    disabled: false, textContent: "", value: "1", contains: () => false,
    addEventListener(event, callback) { this[event] = callback; },
  });
  const constrained = { disabled: true };
  const editable = { disabled: false };
  const controls = [...elements.entries()].filter(([id]) => !["status-line", "properties"].includes(id))
    .map(([, el]) => el).concat(constrained, editable);
  let nextTimer = 0;
  const context = vm.createContext({
    document: { getElementById: id => elements.get(id), querySelectorAll: () => controls, activeElement: null },
    performance: { now: () => now }, AbortController,
    setTimeout: callback => { timers.set(++nextTimer, callback); return nextTimer; },
    clearTimeout: id => timers.delete(id), setInterval: () => {},
    console: { error: () => {} },
    fetch: (url, options) => { calls.push({ url, options }); return h.fetch(url, options); },
    renderTree: () => {}, renderProperties: () => {}, bootScenarioJobs: () => {},
  });
  const run = code => vm.runInContext(code, context);
  for (const file of ["api.js", "app.js"]) {
    const source = fs.readFileSync(path.join(__dirname, "..", "js", file), "utf8");
    run(file === "app.js" ? source.replace(/^boot\(\);$/m, "") : source);
  }
  const h = { context, run, calls, elements, constrained, editable, timers,
    fetch: async () => response(), advance: ms => { now += ms; },
    posts: () => calls.filter(call => call.options.method === "POST"),
  };
  return h;
}

test("API-supplied provenance is labelled, absent metadata stays explicitly unknown", () => {
  const h = propsHarness();
  h.render(`renderWc(main, {
    serial: "WC-1", irrigation_active: true,
    datetime: { y: 2026, mo: 12, d: 6, h: 12, mi: 0, s: 0 },
    schedule: { start_min: 720, duration_min: 15,
      provenance: { start_min: { source: "model", quality: "valid" } } },
    provenance: { irrigation_active: { source: "captured", quality: "good" } },
    tank_water_ml: 1000, tank_capacity_ml: 2000, faults: {} })`);
  const text = h.main.textContent;
  assert.match(text, /Irrigation status: Active \u00b7 source: captured\/measured \u00b7 quality: good/);
  assert.match(text, /Start \(min\): 720 \u00b7 source: synthetic\/model \u00b7 quality: valid/);
  assert.match(text, /Duration \(min\): 15 \u00b7 source: unknown \(not supplied\) \u00b7 quality: unknown \(not supplied\)/);
  assert.match(text, /editable fixture input \(synthetic; not measured\)/);
  assert.doesNotMatch(text, /quality: healthy/);
  assert.doesNotMatch(text, /source: measured/);
});

test("unrecognised or absent provenance never claims measured or healthy", () => {
  const h = propsHarness();
  h.render(`renderWc(main, {
    serial: "WC-1", irrigation_active: false,
    datetime: { y: 2026, mo: 12, d: 6, h: 12, mi: 0, s: 0 },
    schedule: { start_min: 720, duration_min: 15 },
    provenance: { irrigation_active: { source: "mystery", quality: "healthy" } },
    tank_water_ml: 1000, tank_capacity_ml: 2000, faults: {} })`);
  const text = h.main.textContent;
  assert.match(text, /source: unknown \(unrecognized\) \u00b7 quality: unknown \(unrecognized\)/);
  assert.match(text, /source: unknown \(not supplied\)/);
  assert.doesNotMatch(text, /healthy/);
  assert.doesNotMatch(text, /captured\/measured/);
});

test("stale or disconnected state disables mutations and explains why", async () => {
  const h = fencingHarness();
  await h.run("poll()");
  assert.equal(h.run("fixtureWritable()"), true);
  assert.equal(h.editable.disabled, false);
  h.fetch = async () => { throw new Error("offline"); };
  await h.run("poll()");
  assert.equal(h.run("fixtureWritable()"), false);
  assert.equal(h.editable.disabled, true);
  assert.match(h.run("fixtureGateReason()"), /unreachable/);
  assert.match(h.elements.get("status-line").textContent, /fixture actions disabled/);
  await assert.rejects(h.run('postJson("/topology/wc", { tank_water_ml: 1 })'), /action not sent/);
  assert.equal(h.posts().length, 0, "a blocked mutation never reaches the network");
  h.fetch = async () => response();
  await h.run("poll()");
  assert.equal(h.run("fixtureWritable()"), true);
});

test("a late pre-mutation topology response cannot apply or re-enable edits", async () => {
  const h = fencingHarness();
  await h.run("poll()");
  const accepted = h.run("store.topology");
  const late = deferred();
  h.fetch = () => late.promise;
  const oldRead = h.run("poll()");
  h.fetch = async () => response();
  await h.run('postJson("/topology/wc", { tank_water_ml: 9 })');
  assert.equal(h.posts().length, 1);
  late.resolve(response({ ...topology(), sample: "late" }));
  await oldRead;
  assert.equal(h.run("store.topology"), accepted, "outdated snapshot is discarded");
  assert.equal(h.run("fixtureWritable()"), false, "readback still required");
  await assert.rejects(h.run('postJson("/topology/wc", {})'), /action not sent/);
  await h.run("poll()");
  assert.equal(h.run("fixtureWritable()"), true);
});

test("server generation change fences edits until a fresh snapshot", async () => {
  const h = fencingHarness();
  h.fetch = async url => response(url.endsWith("/engine") ? { now_us: 0, generation: 1 } : topology());
  await h.run("poll()");
  await h.run("loadEngine()");
  assert.equal(h.run("fixtureWritable()"), true);
  h.fetch = async url => response(url.endsWith("/engine") ? { now_us: 0, generation: 2 } : topology());
  await h.run("loadEngine()");
  assert.equal(h.run("fixtureWritable()"), false);
  assert.match(h.run("fixtureGateReason()"), /generation changed/);
  assert.equal(h.elements.get("status-line").textContent, "Simulator generation changed; fixture actions disabled until readback");
  await assert.rejects(h.run('postJson("/topology/wc", { tank_water_ml: 1 })'), /action not sent/);
  assert.equal(h.posts().length, 0);
  await h.run("poll()");
  assert.equal(h.run("fixtureWritable()"), true);
});

test("a late mutation response after a generation change does not acknowledge or re-enable", async () => {
  const h = fencingHarness();
  h.fetch = async url => response(url.endsWith("/engine") ? { now_us: 0, generation: 1 } : topology());
  await h.run("poll()");
  await h.run("loadEngine()");
  const pending = deferred();
  h.fetch = url => url.endsWith("/engine")
    ? Promise.resolve(response({ now_us: 0, generation: 1 }))
    : pending.promise;
  const mutation = h.run('postJson("/topology/wc", { tank_water_ml: 4 })');
  h.fetch = async url => response(url.endsWith("/engine") ? { now_us: 0, generation: 2 } : topology());
  await h.run("loadEngine()");
  pending.resolve(response({ ok: true }));
  await mutation;
  assert.equal(h.run("fixtureWritable()"), false, "late response does not re-enable controls");
  assert.match(h.run("store.fixtureNotice"), /arrived after the fixture state changed/);
  assert.match(h.elements.get("status-line").textContent, /generation changed/);
  await h.run("poll()");
  assert.equal(h.run("fixtureWritable()"), true);
});

test("identical topology content keeps its revision and changed content applies a new revision", async () => {
  const h = fencingHarness();
  h.fetch = async () => response(topology("0000000000000001"));
  await h.run("poll()");
  assert.equal(h.run("store.topologyRevision"), "0000000000000001");
  await h.run("poll()");
  assert.equal(h.run("store.topologyRevision"), "0000000000000001");
  assert.equal(h.run("fixtureWritable()"), true);

  h.fetch = async () => response({ ...topology("0000000000000002"), tank_water_ml: 25 });
  await h.run("poll()");
  assert.equal(h.run("store.topologyRevision"), "0000000000000002");
  assert.equal(h.run("store.topology.tank_water_ml"), 25);
  assert.equal(h.run("fixtureWritable()"), true);
});

test("a late older topology revision cannot overwrite a newer apply", async () => {
  const h = fencingHarness();
  h.fetch = async () => response({ ...topology("0000000000000001"), marker: "old" });
  await h.run("poll()");
  const accepted = h.run("store.topology");
  const late = deferred();
  h.fetch = () => late.promise;
  const lateRead = h.run("poll()");
  h.run("topologyRead = null");
  const newer = { ...topology("0000000000000002"), marker: "new" };
  h.fetch = async () => response(newer);
  await h.run("poll()");
  assert.equal(h.run("store.topology.marker"), "new");
  late.resolve(response({ ...topology("0000000000000001"), marker: "stale" }));
  await lateRead;
  assert.equal(h.run("store.topology.marker"), "new", "late older revision is ignored");
  assert.notEqual(h.run("store.topology"), accepted);
  assert.equal(h.run("store.topologyRevision"), "0000000000000002");
});

test("missing or malformed topology revisions fail closed without replacing the snapshot", async () => {
  const bad = [
    (() => { const t = topology(); delete t.revision; return t; })(),
    { ...topology(), revision: null },
    { ...topology(), revision: "" },
    { ...topology(), revision: "deadbeef" },
    { ...topology(), revision: "ABCDEF0000000000" },
    { ...topology(), revision: 12345 },
  ];
  for (const data of bad) {
    const h = fencingHarness();
    h.fetch = async () => response({ ...topology("0000000000000001"), marker: "accepted" });
    await h.run("poll()");
    const snapshot = h.run("store.topology");
    h.fetch = async () => response(data);
    await h.run("poll()");
    assert.equal(h.run("fixtureWritable()"), false);
    assert.equal(h.run("store.topology"), snapshot);
    assert.match(h.run("fixtureGateReason()"), /revision missing or malformed/);
  }
});

test("gate notice explains disabled controls in the properties panel", () => {
  const h = propsHarness({ writable: false, reason: "simulator topology snapshot is stale; resnapshot required" });
  h.context.store.topology = {
    wc: { serial: "WC-1", irrigation_active: false, datetime: {}, schedule: {}, tank_water_ml: 1,
      tank_capacity_ml: 2, faults: {} },
    pcs: [],
  };
  h.context.store.selection = { kind: "wc" };
  h.render("renderProperties()");
  assert.match(h.main.textContent, /Mutation controls disabled: simulator topology snapshot is stale/);
  assert.ok(h.nodes("input").length > 0);
  assert.ok(h.nodes("input").every(input => input.disabled));
});

test("product-controlled projections stay read-only with model provenance labels", () => {
  const h = propsHarness();
  h.render('renderPc(main, { id: 7, serial: "PC-7", address: 2, pump_on: true, pressure_pa: 120000, faults: {} })');
  assert.match(h.main.textContent, /Fixture pump state \(not controller feedback\): On/);
  assert.match(h.main.textContent, /Fixture pressure target \(Pa; not measured pressure\): 120000/);
  assert.match(h.main.textContent, /synthetic\/model/);
  assert.equal(h.nodes("input").length, 7, "only the address and fault inputs remain editable");
  h.main.textContent = "";
  h.render('renderLine(main, 7, { id: 3, valve_open: false, fault_break: false })');
  assert.match(h.main.textContent, /Fixture valve state \(read-only; not physical position\): Closed/);
  assert.equal(h.nodes("input").length, 1, "line rendering adds only the line-break input");
});
