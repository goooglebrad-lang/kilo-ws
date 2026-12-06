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

function harness(overrides = {}, { english = false } = {}) {
  let now = 0, id = 0;
  const timers = new Map(), calls = [], subscriptions = new Set(), el = new Element("main"), documentListeners = {};
  const routes = {
    "/config/owner": owner(), "/config/zones": zones(), "/control/readiness": ready(),
    "/status": { source: "owner" }, "/devices": { devices: [] }, "/network": { pcs: [], vcs: [] },
    "/history/logs?channel=event&limit=20": { entries: [] }, "/telemetry/devices": { devices: [] }, ...overrides,
  };
  const context = vm.createContext({ console, AbortController, performance: { now: () => now },
    document: { hidden: false, getElementById: () => el, createElement: tag => new Element(tag),
      addEventListener: (name, fn) => { documentListeners[name] = fn; },
      removeEventListener: (name, fn) => { if (documentListeners[name] === fn) delete documentListeners[name]; } },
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
      return { ok: !value?.httpStatus, status: value?.httpStatus || 200, json: async () => value };
    },
  });
  for (const file of [...(english ? ["i18n.js"] : []), "api.js", "sections/history.js", "sections/diagnostics.js"]) vm.runInContext(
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
  const all = (node = el) => [node, ...node.children.flatMap(child => all(child))];
  const lookupInput = () => all().find(node => node.id === "diagnostics-lookup-id");
  const lookupResult = () => all().find(node => node.id === "diagnostics-lookup-result");
  const lookup = async value => {
    const input = lookupInput(); input.value = value; input.listeners.input();
    await all().find(node => node.tag === "form").listeners.submit({ preventDefault() {} }); await flush();
  };
  const visibility = hidden => { context.document.hidden = hidden; documentListeners.visibilitychange?.(); };
  return { context, el, routes, calls, timers, subscriptions, run, start, change, refresh, emit, advance, flush, find,
    all, lookup, lookupInput, lookupResult, visibility,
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

const retainedAuthority = "a".repeat(32);
const retainedRecord = (id = "1", patch = {}) => ({ id, zone_id: "9007199254740993", phase: 10, outcome: 4, trigger: 2,
  rejection: 3, effective_revision: "4294967295", isolation_quality: 1,
  requested_ul: "18446744073709551615", reserved_ul: "9007199254740995", common_meter_ul: "0",
  estimated_destination_ul: null, uncertain_ul: "0", accepted_us: "9223372036854775806", started_us: null, finished_us: "20",
  authority: retainedAuthority, read_only: true, permission: false, complete_history: false,
  lookup_scope: "retained_journal", time_basis: "per_operation_monotonic_us_not_utc",
  ready: false, durable: true, duplicate: false, new_admission: false, ...patch });
const retainedRoutes = (patch = {}) => ({ "/operations/authority": { identity: retainedAuthority, retained_lookup: true },
  "/operations?id=1": retainedRecord(), ...patch });

test("deliberate retained lookup reaches outside recent history and never changes readiness or mutates", async () => {
  const h = harness(retainedRoutes()); await h.start(); const health = h.health().textContent;
  assert.equal(h.calls.some(c => c.url.includes("/operations")), false);
  await h.lookup("1");
  assert.deepEqual(h.calls.slice(-3).map(c => c.url), ["/api/v1/operations/authority", "/api/v1/operations?id=1", "/api/v1/operations/authority"]);
  assert.match(h.lookupResult().textContent, /4294967295/);
  assert.match(h.lookupResult().textContent, /Terminal \/ Uncertain/);
  assert.match(h.lookupResult().textContent, /history_rejection_3/);
  assert.match(h.lookupResult().textContent, /history_isolation_1/);
  assert.match(h.lookupResult().textContent, /18446744073709551615 uL/);
  assert.match(h.lookupResult().textContent, /0 uL/);
  assert.match(h.lookupResult().textContent, /history_owner_unknown/);
  assert.equal(h.health().textContent, health);
  const count = h.calls.length; await h.emit(); assert.equal(h.calls.length, count);
  await h.advance(6000); await h.emit();
  assert.equal(h.calls.filter(c => c.url.includes("/operations?id=")).length, 1);
  await h.start(); assert.equal(h.calls.filter(c => c.url.includes("/operations?id=")).length, 1);
  assert.ok(h.calls.every(c => !c.options.method));
  assert.equal(h.calls.some(c => /operations\/history|queue|admit|resume|recover/.test(c.url)), false);
});

test("canonical positive uint64 lookup IDs never pass through Number", async () => {
  const id = "18446744073709551615", h = harness(retainedRoutes({ ["/operations?id=" + id]: retainedRecord(id) }));
  await h.start(); await h.lookup(id); assert.match(h.lookupResult().textContent, /18446744073709551615/);
  for (const bad of ["", "0", "00", "01", "-1", "+1", "1e2", "1.0", " 1", "1 ", "1&x=2", "18446744073709551616", 1]) {
    const count = h.calls.length; await h.lookup(bad);
    assert.equal(h.calls.length, count); assert.equal(h.lookupResult().children.length, 0);
    assert.match(h.text(), /history_lookup_invalid_id/);
  }
});

test("lookup clears previous evidence immediately and distinguishes typed 404 from unknown failures", async () => {
  for (const [response, expected] of [
    [{ httpStatus: 404, error: "not_retained", ready: false, durable: true }, "history_lookup_absent"],
    [{ httpStatus: 404, error: "not_retained", durable: true }, "history_lookup_unavailable"],
    [{ httpStatus: 404, error: "not_active", ready: true, durable: true }, "history_lookup_unavailable"],
    [{ httpStatus: 503, error: "storage_failure" }, "history_lookup_unavailable"],
    [{ httpStatus: 503, error: "not_retained", ready: false, durable: true }, "history_lookup_unavailable"],
    [new Error("transport"), "history_lookup_unavailable"]]) {
    const h = harness(retainedRoutes()); await h.start(); await h.lookup("1");
    assert.equal(h.lookupResult().children.length, 1);
    const pending = deferred(); h.routes["/operations?id=1"] = pending.promise;
    const lookup = h.lookup("1"); await h.flush(); assert.equal(h.lookupResult().children.length, 0);
    pending.resolve(response); await lookup;
    assert.match(h.text(), new RegExp(expected)); assert.equal(h.lookupResult().children.length, 0);
    if (expected !== "history_lookup_absent") assert.doesNotMatch(h.text(), /history_lookup_absent/);
  }
});

test("malformed retained metadata and historical fields fail closed with History's exact validator", async () => {
  for (const patch of [{ id: "2" }, { authority: "b".repeat(32) }, { read_only: false }, { permission: true },
    { complete_history: true }, { lookup_scope: "recent_owner_projection" }, { time_basis: "utc" },
    { ready: undefined }, { durable: 1 }, { duplicate: true }, { new_admission: true },
    { requested_ul: 9007199254740992 }, { common_meter_ul: undefined }, { started_us: "9223372036854775807" },
    { rejection: undefined }, { rejection: "0" }, { rejection: 13 }, { isolation_quality: undefined },
    { isolation_quality: 4 }, { effective_revision: "4294967296" }, { effective_revision: 4 },
    { effective_revision: "01" }, { phase: 11 }, { outcome: -1 }, { zone_id: "0" }]) {
    const h = harness(retainedRoutes({ "/operations?id=1": retainedRecord("1", patch) }));
    await h.start(); await h.lookup("1");
    assert.equal(h.lookupResult().children.length, 0); assert.match(h.text(), /history_lookup_invalid_evidence/);
  }
});

test("retained lookup requires typed owner identity and stable authority even for absence", async () => {
  for (const value of [{ identity: retainedAuthority }, { identity: "0".repeat(32), retained_lookup: true }, null]) {
    const h = harness(retainedRoutes({ "/operations/authority": value })); await h.start(); await h.lookup("1");
    assert.equal(h.calls.some(c => c.url.includes("/operations?id=")), false); assert.match(h.text(), /history_lookup_unavailable/);
  }
  for (const missing of [false, true]) {
    let identities = 0;
    const h = harness(retainedRoutes({ "/operations/authority": () => ({ retained_lookup: true,
      identity: ++identities === 1 ? retainedAuthority : "b".repeat(32) }),
    "/operations?id=1": missing ? { httpStatus: 404, error: "not_retained", ready: true, durable: true } : retainedRecord() }));
    await h.start(); await h.lookup("1"); assert.match(h.text(), /history_lookup_changed/);
    assert.equal(h.lookupResult().children.length, 0); assert.doesNotMatch(h.text(), /history_lookup_absent/);
  }
});

test("superseded, edited, hidden, disposed and reloaded lookup responses cannot publish", async () => {
  for (const action of ["supersede", "edit", "hidden", "hide-show", "dispose", "reload", "refresh", "zone"]) {
    const pending = deferred(), h = harness(retainedRoutes({ "/operations?id=1": pending.promise,
      "/operations?id=2": retainedRecord("2"), "/control/readiness?zone_id=2": ready({ selected_zone: selected("2") }) }));
    await h.start(); const old = h.lookup("1"); await h.flush();
    const signal = h.calls.at(-1).options.signal;
    if (action === "supersede") await h.lookup("2");
    if (action === "edit") { h.lookupInput().value = "2"; h.lookupInput().listeners.input(); }
    if (action === "hidden") h.context.document.hidden = true;
    if (action === "hide-show") { h.visibility(true); h.visibility(false); }
    if (action === "dispose") h.run("leaveDiagnostics()");
    if (action === "reload") await h.start();
    if (action === "refresh") await h.refresh();
    if (action === "zone") await h.change("2");
    if (action !== "hidden") assert.equal(signal.aborted, true, action);
    const before = h.calls.length; pending.resolve(retainedRecord()); await old;
    assert.equal(h.calls.length, before, action);
    if (action === "supersede") assert.match(h.lookupResult().textContent, /Operation ID\n2/);
    else assert.equal(h.lookupResult().children.length, 0, action);
  }
});

test("lookup timeout is bounded even when transport ignores abort", async () => {
  const pending = deferred(), h = harness(retainedRoutes({ "/operations?id=1": pending.promise }));
  await h.start(); const lookup = h.lookup("1"); await h.flush(); const signal = h.calls.at(-1).options.signal;
  await h.advance(3000); await lookup;
  assert.equal(signal.aborted, true); assert.match(h.text(), /history_lookup_unavailable/);
  pending.resolve(retainedRecord()); await h.flush(); assert.equal(h.lookupResult().children.length, 0);
});

test("lookup does not require admission readiness but cannot bypass unavailable owner discovery", async () => {
  const h = harness(retainedRoutes({ "/config/owner": owner({ ready: false }), "/control/readiness": new Error("unavailable") }));
  await h.start(); await h.lookup("1"); assert.equal(h.lookupResult().children.length, 1);
  assert.notEqual(h.health().className, "status-ok");
  for (const value of [owner({ available: false, durable: false }), new Error("offline")]) {
    const unavailable = harness(retainedRoutes({ "/config/owner": value })); await unavailable.start(); await unavailable.lookup("1");
    assert.equal(unavailable.calls.some(c => c.url.includes("/operations")), false);
  }
  h.routes["/config/owner"] = new Error("lost owner"); await h.refresh();
  const before = h.calls.length; await h.lookup("1"); assert.equal(h.calls.length, before);
  assert.equal(h.lookupResult().children.length, 0);
});

test("Diagnostics and History share every rejection and isolation classification without defaults", async () => {
  const h = harness(retainedRoutes(), { english: true }); await h.start();
  const rejections = ["None recorded", "Invalid target", "Configuration revision mismatch", "Not ready", "Missing capability",
    "Outside eligible window", "Budget unavailable", "Scope conflict", "Duplicate request", "Storage failure",
    "Queue or ledger full", "Expired", "Suspended"];
  const isolations = ["No isolation evidence", "Electrical evidence only (not hydraulic isolation or mechanical closure)",
    "Hydraulic isolation evidence", "Mechanical isolation evidence"];
  for (let rejection = 0; rejection <= 12; ++rejection) {
    for (let isolation_quality = 0; isolation_quality <= 3; ++isolation_quality) {
      const data = retainedRecord("1", { rejection, isolation_quality, effective_revision: rejection % 2 ? "0" : "4294967295" });
      h.routes["/operations?id=1"] = data; await h.lookup("1");
      h.context.evidence = data;
      const expected = h.run("renderHistoryRetained(evidence)");
      assert.equal(h.lookupResult().children[0].textContent, expected.textContent);
      assert.ok(h.lookupResult().children[0].children.some(n => n.textContent === rejections[rejection]));
      assert.ok(h.lookupResult().children[0].children.some(n => n.textContent === isolations[isolation_quality]));
    }
  }
  assert.ok(h.calls.every(c => !c.options.method));
});

test("actual English integration explicitly separates recorded lookup, readiness and physical closure", async () => {
  const h = harness(retainedRoutes(), { english: true }); await h.start(); await h.lookup("1");
  assert.match(h.text(), /Recorded operation lookup/);
  assert.match(h.text(), /not current readiness or permission/);
  assert.match(h.text(), /Electrical evidence does not prove hydraulic isolation or mechanical closure/);
  assert.match(h.lookupResult().textContent, /Electrical evidence only \(not hydraulic isolation or mechanical closure\)/);
  assert.match(h.lookupResult().textContent, /Recorded rejection\nNot ready/);
  assert.match(h.lookupResult().textContent, /Effective revision\n4294967295/);
  assert.doesNotMatch(h.text(), /diagnostics_lookup_title|diagnostics_lookup_note/);
});
