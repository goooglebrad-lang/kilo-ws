const { test } = require("node:test");
const assert = require("node:assert/strict");
const vm = require("node:vm");
const fs = require("node:fs");
const path = require("node:path");

const owner = (patch = {}) => ({ source: "owner", mode: "owner", phase: "open", state: "eligibility_unknown",
  run_available: true, readiness_available: true, authority: true, global_ready: true,
  eligibility_complete: false, admission_eligible: false, reasons: [], ...patch });
const legacy = (patch = {}) => ({ source: "legacy", state: "ready", mode: "auto", degraded: false,
  watering_active: false, run_status: "idle", ...patch });
class Element {
  constructor() { this.children = []; this.style = {}; this.textContent = ""; }
  appendChild(child) { this.children.push(child); }
  set innerHTML(value) { this.children = []; }
}

function harness() {
  let now = 0, id = 0;
  const timers = new Map(), streams = [], posts = [];
  const elements = { "status-line": {}, "device-status": {} }, documentListeners = {};
  const context = vm.createContext({ console, API: "/api/v1", performance: { now: () => now },
    document: { getElementById: name => elements[name], createElement: () => new Element(),
      addEventListener: (name, fn) => { documentListeners[name] = fn; },
      querySelectorAll: () => [], hidden: false },
    window: { location: { hash: "#control" }, addEventListener: () => {} },
    setInterval: () => 0,
    fetch: (...args) => { posts.push(args); throw new Error("Status must not submit commands"); },
    setTimeout: (fn, delay) => { const key = ++id; timers.set(key, { fn, at: now + delay }); return key; },
    clearTimeout: key => timers.delete(key),
    EventSource: class {
      constructor(url) { this.url = url; this.listeners = {}; streams.push(this); }
      addEventListener(name, fn) { this.listeners[name] = fn; }
      close() { this.closed = true; }
    },
  });
  for (const file of ["i18n.js", "state.js", "components/header.js"]) {
    vm.runInContext(fs.readFileSync(path.join(__dirname, "..", "js", file), "utf8"), context, { filename: file });
  }
  const run = text => vm.runInContext(text, context);
  run("subscribe(renderHeader); connectSSE()");
  const advance = ms => {
    const end = now + ms;
    for (let count = 0; count < 1000; count++) {
      const next = [...timers].filter(([, timer]) => timer.at <= end).sort((a, b) => a[1].at - b[1].at)[0];
      if (!next) { now = end; return; }
      now = next[1].at; timers.delete(next[0]); next[1].fn();
    }
    throw new Error("Unbounded timer loop");
  };
  const emit = (snap, stream = streams.at(-1)) => stream.listeners.snapshot({ data: JSON.stringify(snap) });
  return { run, emit, advance, streams, elements, posts, timers, context, documentListeners,
    health: () => run("liveHealth()"), fresh: () => run("snapshotFresh()") };
}

test("startup is connecting/unknown, never healthy by default", () => {
  const h = harness();
  assert.equal(h.health(), "unknown"); assert.equal(h.fresh(), false);
  assert.match(h.elements["status-line"].textContent, /Connecting/);
  assert.equal(h.elements["device-status"].textContent, "unknown");
});

for (const [phase, patch, expected] of [
  ["open but incomplete eligibility", {}, "unknown"],
  ["closed", { phase: "closed", authority: false, state: "inhibited" }, "warn"],
  ["suspended", { phase: "suspended", authority: false, state: "inhibited" }, "warn"],
  ["revoked", { phase: "revoked", authority: false, state: "inhibited" }, "warn"],
  ["unavailable", { run_available: false, state: "unavailable" }, "unknown"],
  ["readiness unavailable", { readiness_available: false, reasons: null }, "unknown"],
  ["global inhibition", { global_ready: false, reasons: [{ code: "storage", scope: "global" }] }, "warn"],
  ["fully eligible", { eligibility_complete: true, admission_eligible: true, state: "ready" }, "ok"],
]) test("owner snapshot: " + phase, () => {
  const h = harness();
  h.run("setState({status: {degraded: false, state: 'ready'}})");
  h.emit(owner(patch));
  assert.equal(h.fresh(), true); assert.equal(h.health(), expected);
  assert.equal(h.elements["device-status"].textContent, expected === "warn" ? "Warn" : expected === "ok" ? "OK" : "unknown");
  assert.equal(h.posts.length, 0);
});

test("legacy health requires an explicit degraded field and cannot leak into owner health", () => {
  const h = harness(); h.emit(legacy()); assert.equal(h.health(), "ok");
  h.emit(legacy({ degraded: true })); assert.equal(h.health(), "warn");
  h.emit(legacy({ degraded: undefined })); assert.equal(h.health(), "unknown");
  h.emit(owner()); assert.equal(h.health(), "unknown");
});

test("normal one-shot EOF refreshes, but a failed next connection invalidates old health", () => {
  const h = harness(); h.emit(legacy());
  h.streams[0].onerror();
  assert.equal(h.fresh(), true); assert.match(h.elements["status-line"].textContent, /refreshing/);
  h.advance(2000); assert.equal(h.streams.length, 2);
  h.streams[1].onerror(); assert.equal(h.fresh(), false); assert.equal(h.health(), "unknown");
  assert.equal(h.elements["status-line"].textContent, "Unreachable");
});

test("silent stream expires exactly at the freshness boundary and is closed", () => {
  const h = harness(); h.emit(legacy()); h.advance(5999);
  assert.equal(h.fresh(), true); h.advance(1);
  assert.equal(h.fresh(), false); assert.equal(h.health(), "unknown");
  assert.equal(h.streams[0].closed, true);
  h.advance(2000); assert.equal(h.streams.length, 2);
  h.emit(owner({ authority: false, state: "inhibited" })); assert.equal(h.health(), "warn");
  assert.equal(h.posts.length, 0);
});

test("a connection that never supplies a snapshot is bounded", () => {
  const h = harness(); h.advance(6000);
  assert.equal(h.streams[0].closed, true); assert.equal(h.fresh(), false);
  h.advance(2000); assert.equal(h.streams.length, 2);
});

test("replacement connections ignore late snapshot and error callbacks", () => {
  const h = harness(); const old = h.streams[0];
  h.run("connectSSE()"); h.emit(owner(), h.streams[1]);
  h.emit(legacy(), old); old.onerror();
  assert.equal(h.health(), "unknown"); assert.equal(h.streams[1].closed, undefined);
  h.advance(2000); assert.equal(h.streams.length, 2);
});

test("malformed or incomplete snapshots cannot freshen a previous healthy state", () => {
  for (const bad of [null, [], {}, owner({ authority: "true" }), owner({ reasons: {} }),
    owner({ reasons: null }), { source: "other", ...legacy(), source: "other" }]) {
    const h = harness(); h.emit(legacy()); h.emit(bad);
    assert.equal(h.fresh(), false); assert.equal(h.health(), "unknown");
    assert.equal(h.streams[0].closed, true);
  }
  const h = harness(); h.emit(legacy()); h.streams[0].listeners.snapshot({ data: "{" });
  assert.equal(h.fresh(), false);
});

test("duplicate error notifications do not multiply reconnect loops", () => {
  const h = harness(); h.emit(legacy());
  for (let i = 0; i < 10; i++) h.streams[0].onerror();
  h.advance(2000); assert.equal(h.streams.length, 2);
  assert.ok(h.timers.size <= 1);
});

test("fresh receipt of an eligibility-unknown owner snapshot never becomes permission", () => {
  const h = harness();
  for (let i = 0; i < 10; i++) {
    h.emit(owner()); h.streams.at(-1).onerror(); h.advance(2000);
    assert.equal(h.health(), "unknown");
  }
  assert.equal(h.posts.length, 0);
});

test("returning from browser suspension discards old freshness and requests a complete snapshot", () => {
  const h = harness();
  for (const route of ["Dashboard", "Control", "Watering", "Diagnostics", "Configuration", "Maintenance", "History", "SystemChecks", "Updates"]) {
    h.context["load" + route] = () => {};
  }
  h.context.leaveControl = () => {};
  h.context.leaveHistory = () => {};
  h.context.leaveDiagnostics = () => {};
  h.context.leaveWatering = () => {};
  h.context.renderSafetyControls = () => {};
  for (const id of ["dashboard", "control", "watering", "diagnostics", "configuration", "maintenance", "history", "system-checks", "updates", "footer-ts"]) h.elements[id] = {};
  vm.runInContext(fs.readFileSync(path.join(__dirname, "..", "js", "app.js"), "utf8"), h.context);
  h.emit(legacy()); assert.equal(h.health(), "ok");
  const previous = h.streams.at(-1);
  h.documentListeners.visibilitychange();
  assert.equal(h.fresh(), false); assert.equal(previous.closed, true);
  h.emit(legacy(), previous); assert.equal(h.fresh(), false);
  h.emit(owner()); assert.equal(h.fresh(), true); assert.equal(h.health(), "unknown");
  assert.equal(h.posts.length, 0);
});

test("an inconsistent revoked snapshot cannot render healthy even with optimistic booleans", () => {
  const h = harness(); h.emit(owner({ phase: "revoked", state: "ready", eligibility_complete: true, admission_eligible: true }));
  assert.equal(h.health(), "warn");
});

test("new transport snapshots cannot freshen old telemetry or ignore invalid source quality", () => {
  const h = harness();
  vm.runInContext(fs.readFileSync(path.join(__dirname, "..", "js", "components/status-card.js"), "utf8"), h.context);
  const card = new Element(); h.context.card = card;
  const text = node => [node.textContent, ...node.children.map(text)].join(" ");
  h.emit(legacy());
  h.run("setState({telemetry: {battery_pct: 77, flow_ml_min: 1234, capacity_pct: 88, capacity_ml: 9876, valid: {battery:true, flow:true, capacity:true}}, telemetryReceivedAt: performance.now()})");
  h.run("renderStatusCard(card, state.telemetry, null, null)"); assert.match(text(card), /1234 ml\/min/);
  assert.doesNotMatch(text(card), /\[object HTMLDivElement\]|reserve/i);
  h.run("state.telemetry.valid.flow = false; renderStatusCard(card, state.telemetry, null, null)");
  assert.doesNotMatch(text(card), /1234/);
  h.advance(8000); h.emit(legacy());
  h.run("renderStatusCard(card, state.telemetry, null, null)");
  assert.doesNotMatch(text(card), /77%|9876|9 876|88%/);
});
