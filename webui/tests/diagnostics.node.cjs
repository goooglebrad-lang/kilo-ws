const { test } = require("node:test");
const assert = require("node:assert/strict");
const vm = require("node:vm");
const fs = require("node:fs");
const path = require("node:path");

const owner = (patch = {}) => ({ available: true, durable: true, ready: true,
  revision: "9007199254740993", effective_revision: "9007199254740993", ...patch });
const zones = (patch = {}) => ({ revision: owner().revision, total: 2, offset: 0, next_offset: null,
  zones: [{ id: "9007199254740995" }, { id: "2" }], ...patch });
const ready = (patch = {}) => ({ readable: true, store_ready: true, configuration_ready: true,
  boot_checks_passed: true, run_owned: true, run_frozen: false, run_revoked: false,
  control_suspended: false, budget_configured: true, budget_known: true, budget_uncertain: false,
  budget_ready: true, inventory_seen: true, clock_valid: true, recovery_required: false,
  recovery_commands_pending: false, pending_hazards: false, busy: false, global_ready: true,
  eligibility_complete: false, admission_eligible: false, observed_at_us: "10000000",
  effective_revision: owner().revision, store_status: 0, inventory_ul: "1200000", reasons: [], selected_zone: null, ...patch });
const selected = (id, patch = {}) => ({ zone_id: id, exists: true, commissioned: true,
  enabled: true, configured: true, armed: true, reachable: true, reasons: [], ...patch });
const deferred = () => { let resolve, reject; const promise = new Promise((a, b) => { resolve = a; reject = b; }); return { promise, resolve, reject }; };

class Element {
  constructor(tag) { this.tag = tag; this.children = []; this.listeners = {}; this.value = ""; this.ownText = ""; this.className = ""; }
  appendChild(child) { this.children.push(child); return child; }
  setAttribute(name, value) { this[name] = value; }
  addEventListener(name, fn) { this.listeners[name] = fn; }
  removeEventListener(name, fn) { if (this.listeners[name] === fn) delete this.listeners[name]; }
  set textContent(value) { this.ownText = value; this.children = []; }
  get textContent() { return this.ownText + this.children.map(child => child.textContent).join("\n"); }
  set innerHTML(value) { this.ownText = value; this.children = []; }
}

function harness(overrides = {}) {
  let now = 0, id = 0;
  const timers = new Map(), calls = [], subscriptions = new Set(), el = new Element("main");
  const routes = {
    "/config/owner": owner(), "/config/zones": zones(), "/control/readiness": ready(),
    "/status": { source: "owner" }, "/devices": { devices: [] }, "/network": { pcs: [], vcs: [] },
    "/history/logs?channel=event&limit=20": { entries: [] }, "/telemetry/devices": { devices: [] }, ...overrides,
  };
  const context = vm.createContext({ console, AbortController, performance: { now: () => now },
    document: { hidden: false, getElementById: () => el, createElement: tag => new Element(tag) },
    state: { snapshot: null }, snapshotFresh: () => true,
    subscribe: fn => { subscriptions.add(fn); return () => subscriptions.delete(fn); },
    t: key => key, setState: () => { throw new Error("Diagnostics should not overwrite shared state"); },
    renderNetwork: (node) => { node.textContent = "network observations"; }, renderLogList: () => {},
    setTimeout: (fn, delay) => { timers.set(++id, { fn, at: now + delay }); return id; },
    clearTimeout: key => timers.delete(key),
    fetch: async (url, options = {}) => {
      calls.push({ url, options });
      assert.equal(options.method, undefined, "Only GET requests are allowed");
      const route = url.replace("/api/v1", "");
      const value = typeof routes[route] === "function" ? await routes[route](options) : await routes[route];
      if (value instanceof Error) throw value;
      if (value === undefined) throw new Error("Unexpected route " + route);
      return { ok: true, json: async () => value };
    },
  });
  for (const file of ["api.js", "sections/diagnostics.js"]) vm.runInContext(
    fs.readFileSync(path.join(__dirname, "..", "js", file), "utf8"), context, { filename: file });
  const run = text => vm.runInContext(text, context);
  const flush = async () => { for (let i = 0; i < 50; i++) await Promise.resolve(); };
  const advance = async ms => {
    const end = now + ms;
    for (let count = 0; count < 100; count++) {
      const next = [...timers].filter(([, timer]) => timer.at <= end).sort((a, b) => a[1].at - b[1].at)[0];
      if (!next) { now = end; await flush(); return; }
      now = next[1].at; timers.delete(next[0]); next[1].fn(); await flush();
    }
    throw new Error("Unbounded timers");
  };
  const find = (tag, node = el) => node.tag === tag ? node : node.children.map(child => find(tag, child)).find(Boolean);
  const start = async () => { const promise = run("loadDiagnostics()"); await flush(); return promise; };
  const change = async value => { const input = find("select"); input.value = value; input.listeners.change(); await flush(); };
  const refresh = async () => { find("button").listeners.click(); await flush(); };
  const emit = async () => { context.state.snapshot = {}; subscriptions.forEach(fn => fn()); await flush(); };
  return { context, el, routes, calls, timers, subscriptions, run, start, change, refresh, emit, advance, flush, find,
    health: () => el.children[0].children[2], text: () => el.textContent };
}

test("owner without degraded is not green and exposes full read-only health", async () => {
  const h = harness(); await h.start();
  assert.equal(h.health().textContent, "watering_readiness_unknown"); assert.notEqual(h.health().className, "status-ok");
  for (const key of ["observed_at_us=10000000", "effective_revision=9007199254740993", "eligibility_complete=false",
    "recovery_commands_pending=false", "inventory_ul=1200000", "store_status=0"]) assert.ok(h.text().includes(key), key);
  assert.equal(h.find("select").children[1].value, "9007199254740995");
});

test("global inhibitors remain visible alongside no reported device faults", async () => {
  const h = harness({ "/control/readiness": ready({ global_ready: false, reasons: [{ code: "storage", scope: "global", impact: "admission" }] }) });
  await h.start(); assert.equal(h.health().className, "status-warn");
  assert.match(h.text(), /global: storage \[admission\]/); assert.match(h.text(), /diagnostics_no_reported_faults/);
  assert.match(h.text(), /diagnostics_owner_notice/);
});

test("configured zone preserves uint64 ID and separates scoped and global reasons", async () => {
  const zone = "9007199254740995";
  const h = harness({ ["/control/readiness?zone_id=" + zone]: ready({ selected_zone: selected(zone, {
    armed: false, reasons: [{ code: "zone_unarmed", scope: "zone" }] }), reasons: [{ code: "clock_invalid", scope: "global", impact: "trigger_only" }] }) });
  await h.start(); await h.change(zone);
  assert.match(h.text(), /zone: zone_unarmed/); assert.match(h.text(), /global: clock_invalid/);
  assert.equal(h.health().className, "status-warn"); assert.match(h.text(), /armed=false/);
});

test("late response for previous zone cannot replace the selected zone", async () => {
  const old = deferred();
  const h = harness({ "/control/readiness?zone_id=2": old.promise,
    "/control/readiness?zone_id=9007199254740995": ready({ selected_zone: selected("9007199254740995") }) });
  await h.start(); await h.change("2"); await h.change("9007199254740995");
  old.resolve(ready({ selected_zone: selected("2", { armed: false, reasons: [{ scope: "zone", code: "old_zone" }] }) })); await h.flush();
  assert.doesNotMatch(h.text(), /old_zone/); assert.match(h.text(), /9007199254740995/);
});

test("response for another zone fails closed", async () => {
  const h = harness({ "/control/readiness?zone_id=2": ready({ selected_zone: selected("3") }) });
  await h.start(); await h.change("2"); assert.equal(h.health().textContent, "diagnostics_owner_unavailable");
});

test("configuration and effective revision mismatches fail closed", async () => {
  for (const patch of [
    { "/config/zones": zones({ revision: "3" }) },
    { "/config/owner": owner({ effective_revision: "3" }) },
    { "/control/readiness": ready({ effective_revision: "3" }) },
  ]) { const h = harness(patch); await h.start(); assert.equal(h.health().textContent, "diagnostics_owner_unavailable"); }
});

test("all configured zone pages are revision checked and bounded", async () => {
  const second = "/config/zones?offset=2&expected_revision=" + owner().revision;
  const h = harness({ "/config/zones": zones({ total: 3, next_offset: 2 }),
    [second]: zones({ total: 3, offset: 2, zones: [{ id: "3" }] }) });
  await h.start(); assert.equal(h.find("select").children.length, 4);
  assert.equal(h.find("select").children[3].value, "3");
  h.routes[second] = zones({ total: 3, offset: 2, zones: [{ id: "3" }], revision: "8" }); await h.refresh();
  assert.equal(h.health().textContent, "diagnostics_owner_unavailable");
  for (const page of [zones({ total: 37 }), zones({ next_offset: 0 }), zones({ next_offset: undefined }),
    zones({ total: 3 }), zones({ zones: [{ id: "2" }, { id: "2" }] })]) {
    const bad = harness({ "/config/zones": page }); await bad.start();
    assert.equal(bad.health().textContent, "diagnostics_owner_unavailable");
    assert.ok(bad.calls.length <= 7);
  }
});

test("own read expires at six seconds without polling", async () => {
  const h = harness(); await h.start(); const count = h.calls.length;
  await h.advance(5999); assert.equal(h.health().textContent, "watering_readiness_unknown");
  await h.advance(1); assert.equal(h.health().textContent, "diagnostics_owner_unavailable");
  await h.advance(60000); assert.equal(h.calls.length, count);
});

test("even explicitly complete eligibility requires fresh consistent owner health", async () => {
  const h = harness({ "/control/readiness": ready({ eligibility_complete: true, admission_eligible: true }) });
  await h.start(); assert.equal(h.health().className, "status-ok");
  await h.advance(6000); assert.notEqual(h.health().className, "status-ok");
  h.routes["/control/readiness"] = ready({ eligibility_complete: true, admission_eligible: true,
    observed_at_us: "10000001", budget_ready: false }); await h.refresh();
  assert.equal(h.health().className, "status-warn");
  h.routes["/config/owner"] = owner({ ready: false });
  h.routes["/control/readiness"] = ready({ eligibility_complete: true, admission_eligible: true, observed_at_us: "10000002" });
  await h.refresh(); assert.notEqual(h.health().className, "status-ok");
});

test("removing the selected configured zone does not request global readiness instead", async () => {
  const h = harness({ "/control/readiness?zone_id=2": ready({ selected_zone: selected("2") }) });
  await h.start(); await h.change("2"); const reads = h.calls.filter(call => call.url.includes("/control/readiness")).length;
  h.routes["/config/zones"] = zones({ total: 0, zones: [] }); await h.refresh();
  assert.equal(h.calls.filter(call => call.url.includes("/control/readiness")).length, reads);
  assert.equal(h.health().textContent, "diagnostics_owner_unavailable");
});

test("repeated source observations cannot rejuvenate an expired read", async () => {
  const h = harness(); await h.start(); await h.advance(6000); await h.refresh();
  assert.equal(h.health().textContent, "diagnostics_owner_unavailable");
  h.routes["/control/readiness"] = ready({ observed_at_us: "10000001" }); await h.refresh();
  assert.equal(h.health().textContent, "watering_readiness_unknown");
  h.routes["/control/readiness"] = ready({ observed_at_us: "9999999" }); await h.refresh();
  assert.equal(h.health().textContent, "diagnostics_owner_unavailable");
});

test("fresh snapshots reactivate only needed reads, not hidden or already fresh reads", async () => {
  const h = harness(); await h.start(); const count = h.calls.length;
  await h.emit(); assert.equal(h.calls.length, count);
  await h.advance(6000); h.context.document.hidden = true; await h.emit(); assert.equal(h.calls.length, count);
  h.context.document.hidden = false; h.routes["/control/readiness"] = ready({ observed_at_us: "10000001" }); await h.emit();
  assert.equal(h.calls.length, count + 3); assert.equal(h.health().textContent, "watering_readiness_unknown");
});

test("hiding during owner detection suppresses follow-up reads until a visible refresh", async () => {
  const pending = deferred(), h = harness({ "/config/owner": pending.promise });
  const loading = h.run("loadDiagnostics()"); await h.flush();
  const count = h.calls.length; h.context.document.hidden = true;
  pending.resolve(owner()); await loading;
  assert.equal(h.calls.length, count);
  assert.equal(h.calls.some(call => call.url.includes("/config/zones") || call.url.includes("/control/readiness")), false);
  assert.notEqual(h.health().className, "status-ok");
  h.context.document.hidden = false; await h.emit();
  assert.equal(h.health().textContent, "watering_readiness_unknown");
  assert.equal(h.calls.length, count + 3);
});

test("hiding during zone pagination stops additional pages and readiness acquisition", async () => {
  for (const blockedPage of [0, 2]) {
    const pending = deferred(), second = "/config/zones?offset=2&expected_revision=" + owner().revision;
    const first = zones({ total: 3, next_offset: 2 });
    const h = harness({ "/config/zones": blockedPage === 0 ? pending.promise : first,
      [second]: blockedPage === 2 ? pending.promise : zones({ total: 3, offset: 2, zones: [{ id: "3" }] }) });
    const loading = h.run("loadDiagnostics()"); await h.flush();
    const count = h.calls.length; h.context.document.hidden = true;
    pending.resolve(blockedPage === 0 ? first : zones({ total: 3, offset: 2, zones: [{ id: "3" }] }));
    await loading;
    assert.equal(h.calls.length, count);
    assert.equal(h.calls.some(call => call.url.includes("/control/readiness")), false);
    assert.notEqual(h.health().className, "status-ok");
  }
});

test("readiness completing while hidden cannot publish healthy observations", async () => {
  const pending = deferred(), h = harness({ "/control/readiness": pending.promise });
  const loading = h.run("loadDiagnostics()"); await h.flush();
  h.context.document.hidden = true;
  pending.resolve(ready({ eligibility_complete: true, admission_eligible: true })); await loading;
  assert.notEqual(h.health().className, "status-ok");
  assert.doesNotMatch(h.text(), /eligibility_complete=true/);
});

test("loading diagnostics while hidden starts no HTTP reads", async () => {
  const h = harness(); h.context.document.hidden = true;
  await h.start(); assert.equal(h.calls.length, 0);
  assert.equal(h.health().textContent, "diagnostics_owner_unavailable");
});

test("incomplete and malformed readiness never becomes healthy", async () => {
  for (const value of [null, {}, ready({ readable: false }), ready({ reasons: null }), ready({ selected_zone: {} }),
    ready({ global_ready: "true" }), ready({ observed_at_us: 123 }), ready({ eligibility_complete: undefined }),
    ready({ reasons: [{ scope: "zone", code: "storage" }] }), ready({ inventory_ul: 10 })]) {
    const h = harness({ "/control/readiness": value }); await h.start();
    assert.equal(h.health().textContent, "diagnostics_owner_unavailable"); assert.notEqual(h.health().className, "status-ok");
  }
});

test("owner detection or readiness failure never falls back to green legacy status", async () => {
  for (const endpoint of ["/config/owner", "/control/readiness"]) {
    const h = harness({ [endpoint]: new Error("unavailable"), "/status": { degraded: false } }); await h.start();
    assert.equal(h.health().textContent, "diagnostics_owner_unavailable"); assert.notEqual(h.health().className, "status-ok");
  }
});

test("history and independent legacy failures cannot hide owner diagnostics", async () => {
  const h = harness({ "/history/logs?channel=event&limit=20": new Error("history"),
    "/devices": new Error("devices"), "/network": new Error("network"), "/telemetry/devices": new Error("telemetry") });
  await h.start(); assert.equal(h.health().textContent, "watering_readiness_unknown"); assert.match(h.text(), /observed_at_us=/);
  assert.doesNotMatch(h.text(), /diagnostics_no_reported_faults/);
});

test("bounded deadline covers owner requests even if transport ignores abort", async () => {
  const stuck = deferred(), h = harness({ "/config/owner": stuck.promise });
  const loading = h.run("loadDiagnostics()"); await h.flush(); await h.advance(3000); await loading;
  assert.equal(h.health().textContent, "diagnostics_owner_unavailable");
  assert.equal(h.calls.find(call => call.url.endsWith("/config/owner")).options.signal.aborted, true);
  stuck.resolve(owner()); await h.flush(); assert.equal(h.calls.filter(call => call.url.endsWith("/config/zones")).length, 0);
});

test("route disposal aborts reads, removes listeners and prevents late rendering", async () => {
  const stuck = deferred(), h = harness({ "/control/readiness": stuck.promise });
  const loading = h.run("loadDiagnostics()"); await h.flush(); const before = h.text();
  h.run("leaveDiagnostics()"); await h.flush(); await loading;
  assert.equal(h.subscriptions.size, 0); assert.equal(h.timers.size, 0);
  assert.equal(h.calls.at(-1).options.signal.aborted, true);
  stuck.resolve(ready()); await h.flush(); await h.emit(); await h.advance(30000);
  assert.equal(h.text(), before); assert.equal(h.find("button").listeners.click, undefined);
});

test("reload generation ignores old owner detection", async () => {
  const old = deferred(), h = harness({ "/config/owner": old.promise });
  const loading = h.run("loadDiagnostics()"); await h.flush(); h.routes["/config/owner"] = owner(); await h.start();
  old.resolve({ available: false, durable: false }); await h.flush(); await loading;
  assert.equal(h.health().textContent, "watering_readiness_unknown"); assert.equal(h.subscriptions.size, 1);
});

test("all interactions are GET only and cannot invent eligibility", async () => {
  const h = harness({ "/control/readiness?zone_id=2": ready({ selected_zone: selected("2") }) });
  await h.start(); await h.change("2"); await h.refresh(); await h.advance(6000); await h.emit();
  assert.ok(h.calls.every(call => !call.options.method));
  assert.ok(h.calls.every(call => !/arm|clear|recover|resume|operations/.test(call.url)));
  assert.doesNotMatch(h.text(), /eligibility_complete=true|admission_eligible=true/);
});
