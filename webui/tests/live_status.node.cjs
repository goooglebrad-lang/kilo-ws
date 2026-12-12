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
  addEventListener() {}
  setAttribute() {}
  set innerHTML(value) { this.children = []; }
}

function harness() {
  let now = 0, id = 0;
  const timers = new Map(), streams = [], posts = [];
  const elements = { "status-line": {}, "device-status": {}, "connection-icon": {}, "device-icon": {}, "connection-announcement": {} }, documentListeners = {};
  const context = vm.createContext({ console, API: "/api/v1", performance: { now: () => now },
    dashboardBudgetController: null, dashboardBudgetCanRefresh: () => false,
    invalidateDashboardBudget() {}, invalidateSetupTank() {}, suspendConfigurationBudget() {}, resumeConfigurationTime() {},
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
  assert.equal(h.elements["connection-icon"].textContent, "?");
  assert.equal(h.elements["device-icon"].textContent, "?");
});

test("connection announcement remains unreachable across retries and locale changes until recovery", () => {
  const h = harness(), live = h.elements["connection-announcement"];
  let value = live.textContent, writes = 0;
  Object.defineProperty(live, "textContent", { get: () => value, set: v => { value = v; writes++; } });
  assert.equal(value, "Connecting…");
  h.streams[0].onerror(); assert.equal(value, "Unreachable");
  for (let i = 0; i < 3; i++) {
    const before = writes; h.advance(2000);
    assert.equal(h.elements["status-line"].textContent, "Connecting…");
    h.streams.at(-1).onerror();
    assert.equal(value, "Unreachable"); assert.equal(writes, before);
  }
  h.run('setLocale("ru")'); assert.equal(value, "Нет связи");
  h.advance(2000); assert.equal(value, "Нет связи");
  h.emit(legacy()); assert.equal(value, "Подключено");
  h.run('setLocale("en")'); assert.equal(value, "Connected");
  h.run("setState({connected: false, connection: 'connecting'})");
  assert.equal(value, "Connecting…");
});

test("header icons follow existing freshness and health without implying activity or permission", () => {
  const h = harness();
  h.emit(legacy({ watering_active: true }));
  assert.equal(h.elements["connection-icon"].textContent, "✔");
  assert.equal(h.elements["device-icon"].textContent, "✔");
  h.emit(legacy({ degraded: true }));
  assert.equal(h.elements["device-icon"].textContent, "⚠");
  h.streams[0].onerror();
  assert.equal(h.elements["connection-icon"].textContent, "⚠");
  h.advance(2000); h.streams[1].onerror();
  assert.equal(h.elements["connection-icon"].textContent, "✖");
  assert.equal(h.elements["device-icon"].textContent, "?");
  assert.equal(h.posts.length, 0);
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

function loadApp(h) {
  for (const route of ["Dashboard", "Control", "Watering", "Diagnostics", "Configuration", "Maintenance", "History", "SystemChecks", "Updates", "Logs"]) {
    h.context["load" + route] = () => {};
  }
  h.context.leaveControl = () => {};
  h.context.leaveHistory = () => {};
  h.context.leaveDiagnostics = () => {};
  h.context.diagnosticsChecksContext = null;
  h.context.diagnosticsChecksFocus = null;
  h.context.leaveSystemChecks = () => {};
  h.context.leaveWatering = () => {};
  h.context.renderSafetyControls = () => {};
  for (const id of ["dashboard", "control", "watering", "diagnostics", "configuration", "maintenance", "history", "system-checks", "updates", "logs", "footer-ts", "header-date", "header-time"]) h.elements[id] = {};
  h.elements["skip-link"] = { setAttribute() {}, addEventListener() {} };
  h.elements["h-control"] = { id: "h-control", setAttribute() {} };
  vm.runInContext(fs.readFileSync(path.join(__dirname, "..", "js", "app.js"), "utf8"), h.context);
}

test("returning from browser suspension discards old freshness and requests a complete snapshot", () => {
  const h = harness();
  loadApp(h);
  h.emit(legacy()); assert.equal(h.health(), "ok");
  const previous = h.streams.at(-1);
  h.documentListeners.visibilitychange();
  assert.equal(h.fresh(), false); assert.equal(previous.closed, true);
  h.emit(legacy(), previous); assert.equal(h.fresh(), false);
  h.emit(owner()); assert.equal(h.fresh(), true); assert.equal(h.health(), "unknown");
  assert.equal(h.posts.length, 0);
});

test("controller clock has independent monotonic freshness compatible with 30-second polling", () => {
  const h = harness();
  h.run("recordStatus({time_epoch_s: 1704067200, time_offset_min: 90})");
  assert.equal(h.run("statusClockNow().toISOString()"), "2024-01-01T01:30:00.000Z");
  h.advance(30000);
  assert.equal(h.fresh(), false);
  assert.equal(h.run("statusClockNow().toISOString()"), "2024-01-01T01:30:30.000Z");
  h.advance(29999); h.emit(legacy());
  assert.notEqual(h.run("statusClockNow()"), null);
  h.advance(1);
  assert.equal(h.fresh(), true);
  assert.equal(h.run("statusClockNow()"), null);
  h.run("recordStatus({time_epoch_s: 1704067260, time_offset_min: -60})");
  assert.equal(h.run("statusClockNow().toISOString()"), "2023-12-31T23:01:00.000Z");
});

test("clock rejects missing, nonfinite, out-of-range and backwards sources without wall-clock fallback", () => {
  const h = harness();
  h.context.Date = class extends Date {
    constructor(...args) { assert.equal(args.length, 1); super(...args); }
    static now() { throw new Error("No client wall clock"); }
  };
  loadApp(h);
  assert.equal(h.elements["footer-ts"].textContent, "--/--/-- --:--");
  for (const source of ["null", "{}", "{time_epoch_s: 1}",
    "{time_epoch_s: NaN, time_offset_min: 0}", "{time_epoch_s: 1, time_offset_min: Infinity}",
    "{time_epoch_s: 1e20, time_offset_min: 0}", "{time_epoch_s: '1', time_offset_min: 0}"]) {
    h.run("recordStatus({time_epoch_s: 1704067200, time_offset_min: 90})");
    assert.equal(h.elements["header-time"].textContent, "01:30");
    h.run(`recordStatus(${source})`);
    assert.equal(h.run("statusClockNow()"), null);
    assert.equal(h.elements["header-date"].textContent, "--/--/--");
    assert.equal(h.elements["header-time"].textContent, "--:--");
  }
  h.run("recordStatus({time_epoch_s: 1, time_offset_min: 0}, performance.now() + 1)");
  assert.equal(h.run("statusClockNow()"), null);
});

function clockRequests() {
  const h = harness(), requests = [];
  h.context.getJson = url => new Promise((resolve, reject) => requests.push({ url, resolve, reject }));
  loadApp(h);
  return { h, requests };
}

test("overlapping status refreshes ignore older responses without merging stale fields", async () => {
  const { h, requests } = clockRequests();
  h.run("setState({status: {device: 'keep'}})");
  const latest = h.run("refreshStatusClock()");
  requests[1].resolve({ time_epoch_s: 1704067260, time_offset_min: 0 });
  await latest;
  requests[0].resolve({ time_epoch_s: 1, time_offset_min: 0 });
  await new Promise(setImmediate);
  assert.equal(h.run("state.status.device"), undefined);
  assert.equal(h.run("state.status.time_epoch_s"), 1704067260);
  assert.equal(h.elements["header-time"].textContent, "00:01");
});

test("delayed refresh cannot overwrite a status recorded by another loader", async () => {
  const { h, requests } = clockRequests();
  h.advance(1000);
  h.run("recordStatus({time_epoch_s: 1704067200, time_offset_min: 90})");
  requests[0].resolve({ time_epoch_s: 1, time_offset_min: 0 });
  await new Promise(setImmediate);
  assert.equal(h.run("state.status.time_epoch_s"), 1704067200);
  assert.equal(h.elements["header-time"].textContent, "01:30");
});

test("failed refreshes cannot revive an older request or extend source freshness", async () => {
  const { h, requests } = clockRequests();
  h.run("recordStatus({time_epoch_s: 1704067200, time_offset_min: 0})");
  h.advance(30000);
  const refresh = h.run("refreshStatusClock()");
  requests[1].reject(new Error("offline"));
  await refresh;
  requests[0].resolve({ time_epoch_s: 1, time_offset_min: 0 });
  await new Promise(setImmediate);
  assert.equal(h.run("state.status.time_epoch_s"), 1704067200);
  h.advance(30000); h.emit(legacy());
  assert.equal(h.elements["footer-ts"].textContent, "--/--/-- --:--");
});

test("delayed status receipts use request-start age and expired requests are discarded", async () => {
  const { h, requests } = clockRequests();
  h.advance(30000);
  requests[0].resolve({ time_epoch_s: 1704067200, time_offset_min: 0 });
  await new Promise(setImmediate);
  assert.equal(h.run("statusClockNow().toISOString()"), "2024-01-01T00:00:30.000Z");
  const refresh = h.run("refreshStatusClock()");
  h.advance(60000);
  requests[1].resolve({ time_epoch_s: 1, time_offset_min: 0 });
  await refresh;
  assert.equal(h.run("state.status.time_epoch_s"), 1704067200);
  assert.equal(h.run("statusClockNow()"), null);
});

function dashboardRequests() {
  const { h, requests } = clockRequests(), cards = [];
  h.elements["status-card"] = {};
  h.elements["debug-panel"] = {};
  h.context.renderDebugPanel = () => {};
  h.context.renderStatusCard = (el, telemetry, environment, status) => cards.push(status);
  vm.runInContext(fs.readFileSync(path.join(__dirname, "..", "js", "sections/dashboard.js"), "utf8"), h.context);
  return { h, requests, cards };
}

test("dashboard status shares request generations with periodic clock refreshes in both directions", async () => {
  for (const dashboardFirst of [true, false]) {
    for (const failLatest of [true, false]) {
      const { h, requests, cards } = dashboardRequests();
      const older = h.run(dashboardFirst ? "loadDashboardStatus()" : "refreshStatusClock()");
      const newer = h.run(dashboardFirst ? "refreshStatusClock()" : "loadDashboardStatus()");
      if (failLatest) requests[2].reject(new Error("offline"));
      else requests[2].resolve({ time_epoch_s: 1704067260, time_offset_min: 0 });
      await newer;
      requests[1].resolve({ time_epoch_s: 1, time_offset_min: 0 });
      await older;
      requests[0].resolve({ time_epoch_s: 2, time_offset_min: 0 });
      await new Promise(setImmediate);
      assert.equal(h.run("state.status && state.status.time_epoch_s"), failLatest ? null : 1704067260);
      assert.equal(h.elements["header-time"].textContent, failLatest ? "--:--" : "00:01");
      assert.equal(cards.at(-1), h.run("state.status"));
      assert.equal(h.posts.length, 0);
    }
  }
});

test("dashboard responses cannot overwrite an intervening status record", async () => {
  const { h, requests, cards } = dashboardRequests();
  const loading = h.run("loadDashboardStatus()");
  h.advance(1000);
  h.run("recordStatus({time_epoch_s: 1704067200, time_offset_min: 90, device: 'new'})");
  requests[1].resolve({ time_epoch_s: 1, time_offset_min: 0, device: "old" });
  await loading;
  assert.equal(h.run("state.status.device"), "new");
  assert.equal(cards.at(-1).device, "new");
  assert.equal(h.elements["header-time"].textContent, "01:30");
});

test("dashboard request age starts before fetching and rejects expired or invalid ages", async () => {
  for (const age of [30000, 59999, 60000, 90000, -1, NaN, Infinity]) {
    const { h, requests, cards } = dashboardRequests();
    const loading = h.run("loadDashboardStatus()");
    h.context.performance.now = () => age;
    requests[1].resolve({ time_epoch_s: 1704067200, time_offset_min: 0 });
    await loading;
    const accepted = Number.isFinite(age) && age >= 0 && age < 60000;
    assert.equal(h.run("state.status !== null"), accepted, String(age));
    assert.equal(cards.at(-1), h.run("state.status"));
    if (accepted) {
      assert.equal(h.run("statusClockNow().getTime()"), 1704067200000 + age);
      h.context.performance.now = () => 60000;
      assert.equal(h.run("statusClockNow()"), null);
    }
  }
});

test("dashboard partial responses never revive old clock or display fields", async () => {
  const { h, requests, cards } = dashboardRequests();
  h.run("recordStatus({time_epoch_s: 1704067200, time_offset_min: 90, device: 'old', degraded: false})");
  const loading = h.run("loadDashboardStatus()");
  requests[1].resolve({ device: "new" });
  await loading;
  assert.equal(h.run("statusClockNow()"), null);
  assert.equal(h.run("state.status.time_epoch_s"), undefined);
  assert.equal(h.run("state.status.degraded"), undefined);
  assert.equal(cards.at(-1).device, "new");
  assert.equal(h.elements["header-time"].textContent, "--:--");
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
