const { test } = require("node:test");
const assert = require("node:assert/strict");
const vm = require("node:vm");
const fs = require("node:fs");
const path = require("node:path");

class Element {
  constructor(tag) { this.tag = tag; this.children = []; this.ownText = ""; this.style = {}; }
  appendChild(child) { this.children.push(child); return child; }
  set textContent(value) { this.ownText = String(value); this.children = []; }
  get textContent() { return [this.ownText, ...this.children.map(child => child.textContent)].join(" "); }
  set innerHTML(value) { this.ownText = value; this.children = []; }
  addEventListener(name, fn) { this[name] = fn; }
  setAttribute() {}
}

function harness() {
  const elements = {}, state = { telemetryReceivedAt: 0, environmentReceivedAt: 0 };
  const context = vm.createContext({ console, performance: { now: () => 0 }, SNAPSHOT_MAX_AGE_MS: 6000,
    state, snapshotFresh: () => true, liveHealth: () => "unknown", currentBudget: () => null,
    currentRoute: () => "dashboard",
    setState: patch => Object.assign(state, patch),
    document: { createElement: tag => new Element(tag),
      getElementById: id => elements[id] ||= new Element("div") },
    renderNetwork: () => {},
  });
  for (const file of ["i18n.js", "components/log-list.js", "components/status-card.js",
    "sections/dashboard.js", "sections/diagnostics.js"]) {
    vm.runInContext(fs.readFileSync(path.join(__dirname, "..", "js", file), "utf8"), context, { filename: file });
  }
  return { context, elements, state, run: source => vm.runInContext(source, context) };
}

test("mixed scalar logs label channels and values without implying volume or successful delivery", () => {
  const h = harness();
  h.context.entries = ["event", "pressure", "temperature", "watering"].map((channel, i) =>
    ({ channel, value: i, ts_epoch: 1700000000, time_valid: true }));
  const el = h.run("document.createElement('div')"); h.context.el = el;
  h.run("renderLogList(el, entries, {})");
  const table = el.children[1].children[0];
  assert.deepEqual(table.children[0].children[0].children.map(cell => cell.textContent.trim()),
    ["Timestamp", "Channel", "Scalar value (channel units)", "Timestamp quality", "Sample quality", "Delivery outcome"]);
  table.children[1].children.forEach((row, i) => {
    const cells = row.children.map(cell => cell.textContent.trim());
    assert.equal(cells[1], h.context.entries[i].channel);
    assert.equal(cells[2], String(i));
    assert.deepEqual(cells.slice(3), ["Valid timestamp", "unknown", "unknown"]);
    assert.ok(row.children.every(cell => cell.className !== "status-ok"));
  });
  assert.doesNotMatch(el.textContent, /Volume|Lane|\bOK\b|success/i);
});

test("timestamp and sample quality are independent and never determine delivery outcome", () => {
  const h = harness();
  for (const [time_valid, sample_valid, time, sample] of [
    [true, false, "Valid timestamp", "Invalid sample"],
    [false, true, "Invalid timestamp", "Valid sample"],
    [true, true, "Valid timestamp", "Valid sample"],
    [undefined, undefined, "unknown", "unknown"],
    ["true", "true", "unknown", "unknown"],
  ]) {
    h.context.entry = { channel: "event", value: 0, ts_epoch: 1700000000, time_valid, sample_valid, outcome: "success" };
    const row = h.run("logRow(entry)");
    assert.deepEqual(row.children.slice(3).map(cell => cell.textContent.trim()), [time, sample, "unknown"]);
    if (time_valid !== true) assert.equal(row.children[0].textContent.trim(), "\u2014");
  }
});

test("malformed timestamps and values cannot manufacture readable evidence", () => {
  const h = harness();
  for (const ts_epoch of [undefined, null, "1700000000", NaN, Infinity, 1e100]) {
    h.context.entry = { time_valid: true, ts_epoch, value: Infinity };
    const cells = h.run("logRow(entry)").children.map(cell => cell.textContent.trim());
    assert.equal(cells[0], "\u2014"); assert.equal(cells[2], "unknown");
    assert.equal(cells[3], "unknown"); assert.equal(cells[5], "unknown");
  }
});

test("empty scalar logs preserve six-column structure and cursor paging", () => {
  const h = harness(); let calls = 0;
  h.context.more = () => calls++;
  const el = h.run("document.createElement('div')"); h.context.el = el;
  h.run("renderLogList(el, [], { nextCursor: 0, onMore: more })");
  assert.equal(el.children[1].children[0].children[1].children[0].children[0].colSpan, 6);
  el.children[2].click(); assert.equal(calls, 1);
});

test("dashboard and diagnostics suppress unqualified VC pressure even with optimistic metadata", async () => {
  for (const patch of [{}, { capabilities: { pressure: true } },
    { provenance: { pressure: "measured" } }, { pressure_source: "simulator_model" }]) {
    const h = harness();
    const vc = { serial: "VC1", online: true, pressure_pa: 987654, light_lux: 321, temp_mc: 23000,
      valid: { pressure: true, light: true, temp: true }, ...patch };
    h.context.getJson = async () => ({ devices: [vc] });
    await h.run("loadDashboardEnvironment()");
    const dashboard = h.elements["status-card"].textContent;
    assert.match(dashboard, /321 lx/); assert.match(dashboard, /23.0/);
    assert.doesNotMatch(dashboard, /987654|pressure|\bPa\b/i);
    h.context.data = { telemetryDevices: { devices: [vc] }, network: { pcs: [], vcs: [] }, events: { entries: [] } };
    const el = h.run("document.createElement('div')"); h.context.el = el;
    h.run("renderDiagnostics(el, data)");
    assert.match(el.textContent, /321 lx/); assert.match(el.textContent, /23.00/);
    assert.doesNotMatch(el.textContent, /987654|pressure|\bPa\b/i);
  }
});

test("Home shows on-time only when uptime is explicitly qualified", () => {
  const h = harness();
  h.state.telemetry = { uptime_s: 1296000, battery_pct: 80, flow_ml_min: 5, capacity_pct: 50,
    valid: { battery: true, flow: true, capacity: true } };
  h.state.telemetryReceivedAt = 0;
  h.state.status = {};
  const el = h.run("document.createElement('div')");
  h.context.el = el;
  h.run("renderStatusCard(el, state.telemetry, null, state.status)");
  assert.match(el.textContent, /Uptime unavailable/i);
  assert.doesNotMatch(el.textContent, /1296000|15 days/);
  h.state.telemetry = { ...h.state.telemetry, valid: { ...h.state.telemetry.valid, uptime: true } };
  h.run("renderStatusCard(el, state.telemetry, null, state.status)");
  assert.match(el.textContent, /Uptime 15 d/);
});
