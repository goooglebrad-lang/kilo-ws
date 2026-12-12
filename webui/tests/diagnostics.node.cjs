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
  constructor(tag) { this.tag = tag; this.children = []; this.listeners = {}; this.value = ""; this.ownText = ""; this.className = ""; this.parent = null; }
  appendChild(child) { child.parent = this; this.children.push(child); return child; }
  setAttribute(name, value) { this[name] = value; }
  addEventListener(name, fn) { this.listeners[name] = fn; }
  removeEventListener(name, fn) { if (this.listeners[name] === fn) delete this.listeners[name]; }
  remove() { if (this.parent) this.parent.children = this.parent.children.filter(child => child !== this); this.parent = null; }
  set textContent(value) { this.ownText = value; this.children = []; }
  get textContent() { return this.ownText + this.children.map(child => child.textContent).join("\n"); }
  set innerHTML(value) { this.ownText = value; this.children = []; }
}

function harness(overrides = {}, { english = false } = {}) {
  let now = 0, id = 0;
  const timers = new Map(), calls = [], subscriptions = new Set(), el = new Element("main"), documentListeners = {};
  const routes = {
    "/config/owner": owner(), "/config/zones": zones(), "/control/readiness": ready(),
    "/status": { source: "owner" }, "/devices": { devices: [] }, "/network": { wc_faults: [], pc_count: 0, vc_count: 0, pcs: [], vcs: [] },
    "/history/logs?channel=event&limit=20": { entries: [] }, "/telemetry/devices": { devices: [] }, ...overrides,
  };
  const context = vm.createContext({ console, AbortController, location: { pathname: "/", search: "", hash: "#diagnostics" }, performance: { now: () => now },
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
      const route = url.replace("/api/v1", "");
      if (options.method === "POST") assert.equal(route, "/diagnostics/fault-acks/ack", "Only the fault ack endpoint may be mutated");
      else assert.equal(options.method, undefined, "Only GET requests are allowed");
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

test("VC telemetry distinguishes empty, failed, and malformed responses", async () => {
  for (const [body, expected] of [[{ devices: [] }, "diagnostics_sensors_empty"],
    [new Error("offline"), "status_unavailable"], [null, "status_unavailable"],
    [{}, "status_unavailable"], [{ devices: {} }, "status_unavailable"],
    [{ devices: [null] }, "status_unavailable"]]) {
    const h = harness({ "/telemetry/devices": body }); await h.start();
    const panel = h.all().find(node => node.tag === "h3" && node.textContent === "diagnostics_sensors").parent;
    assert.match(panel.textContent, new RegExp(expected));
    assert.equal(h.calls.some(call => call.options.method), false);
  }
});

test("VC telemetry qualifies identity, online state and individual integer readings", async () => {
  const valid = { light: true, temp: true, moisture: true, pressure: true };
  const h = harness({ "/telemetry/devices": { devices: [
    { serial: "VC-1", online: true, valid, light_lux: 0, temp_mc: -12345, moisture_pct: 42, pressure_pa: 9999 },
    { serial: "VC-2", online: false, valid, light_lux: 321, temp_mc: 22222, moisture_pct: 88 },
    { serial: "VC-3", online: true, valid: { light: "true", temp: true, moisture: true }, light_lux: 123, temp_mc: null, moisture_pct: "77" },
    { serial: "VC-4", online: "true", valid, light_lux: 456, temp_mc: 12345, moisture_pct: 91 },
    { serial: {}, online: true, valid: { light: true, temp: false, moisture: true }, light_lux: 1.5, temp_mc: 9000, moisture_pct: 1e30 },
  ] } });
  await h.start();
  const panel = h.all().find(node => node.tag === "h3" && node.textContent === "diagnostics_sensors").parent;
  const rows = panel.children[3].children[0].children.map(node => node.textContent);
  assert.match(rows[0], /VC-1.*status_online.*0 lx.*-12\.35 °C.*42%/);
  assert.doesNotMatch(rows[0], /9999|pressure/i);
  assert.match(rows[1], /VC-2.*status_offline/);
  for (const row of rows.slice(1)) assert.doesNotMatch(row, /321|22222|88%|123 lx|77%|456|91%|1\.5|9000|1e\+30/);
  assert.match(rows[2], /VC-3.*status_online.*status_unavailable/);
  assert.match(rows[3], /VC-4.*status_unavailable/);
  assert.match(rows[4], /^status_unavailable.*status_online/);
});

test("VC telemetry empty and unavailable messages are localized", async () => {
  for (const [locale, empty, unavailable] of [["en", /No VC sensor entries reported/, /unavailable/],
    ["ru", /Нет данных датчиков VC/, /недоступно/]]) {
    for (const [body, expected] of [[{ devices: [] }, empty], [{ devices: null }, unavailable]]) {
      const h = harness({ "/telemetry/devices": body }, { english: true });
      h.run(`currentLocale = "${locale}"`); await h.start();
      const panel = h.all().find(node => node.tag === "h3" && node.textContent === h.run('t("diagnostics_sensors")')).parent;
      assert.match(panel.textContent, expected);
    }
  }
});

test("sensor receipt expires and explicit refresh never retains failed readings", async () => {
  const sample = { devices: [{ serial: "VC-fresh", online: true, valid: { light: true, temp: true, moisture: true },
    light_lux: 20, temp_mc: 21000, moisture_pct: 100 }] };
  const h = harness({ "/telemetry/devices": sample }); await h.start();
  const panel = h.all().find(node => node.tag === "h3" && node.textContent === "diagnostics_sensors").parent;
  const button = () => h.all(panel).find(node => node.tag === "button");
  assert.match(panel.textContent, /VC-fresh.*20 lx.*21\.00 °C.*100%/);
  assert.match(panel.textContent, /diagnostics_sensors_freshness/);
  await h.advance(5999); assert.match(panel.textContent, /VC-fresh/);
  await h.advance(1); assert.doesNotMatch(panel.textContent, /VC-fresh/);
  assert.match(panel.textContent, /status_unavailable/);
  h.routes["/telemetry/devices"] = sample; button().listeners.click(); await h.flush();
  assert.match(panel.textContent, /VC-fresh/);
  h.routes["/telemetry/devices"] = new Error("failed"); button().listeners.click(); await h.flush();
  assert.doesNotMatch(panel.textContent, /VC-fresh/); assert.match(panel.textContent, /status_unavailable/);
  assert.equal(h.calls.some(call => call.options.method), false);
});

test("sensor reads are fenced on hide, resume, replacement and route departure", async () => {
  const sample = name => ({ devices: [{ serial: name, online: true, valid: { light: true }, light_lux: 1 }] });
  const h = harness({ "/telemetry/devices": sample("initial") }); await h.start();
  const panel = h.all().find(node => node.tag === "h3" && node.textContent === "diagnostics_sensors").parent;
  const button = h.all(panel).find(node => node.tag === "button");
  const pending = deferred(); h.routes["/telemetry/devices"] = pending.promise;
  button.listeners.click(); await h.flush(); assert.doesNotMatch(panel.textContent, /initial/);
  h.visibility(true); assert.equal(button.disabled, true);
  h.routes["/telemetry/devices"] = sample("resumed"); h.visibility(false); await h.flush();
  assert.match(panel.textContent, /resumed/);
  pending.resolve(sample("late")); await h.flush(); assert.doesNotMatch(panel.textContent, /late/);
  const next = deferred(); h.routes["/telemetry/devices"] = next.promise; button.listeners.click(); await h.flush();
  h.context.location.hash = "#history"; next.resolve(sample("departed")); await h.flush();
  assert.doesNotMatch(panel.textContent, /departed/);
});

test("sensor ranges and malformed independent device inventory fail closed", async () => {
  for (const inventory of [{ devices: {} }, { devices: [null, {}, { id: 3, online: true }] }]) {
    const h = harness({ "/devices": inventory, "/telemetry/devices": { devices: [
      { serial: "VC-bad", online: true, valid: { light: true, temp: true, moisture: true }, light_lux: -1, temp_mc: -273151, moisture_pct: 101 },
      { serial: "VC-zero", online: true, valid: { light: true, moisture: true }, light_lux: 0, moisture_pct: 0 },
      { serial: "VC-boundary", online: true, valid: { temp: true }, temp_mc: -273150 },
      { serial: "VC-hot", online: true, valid: { temp: true }, temp_mc: 999999999 },
    ] } });
    await h.start();
    const panel = h.all().find(node => node.tag === "h3" && node.textContent === "diagnostics_sensors").parent;
    assert.match(panel.textContent, /VC-bad.*sensor_light: status_unavailable.*sensor_temp: status_unavailable.*sensor_moisture: status_unavailable/);
    assert.match(panel.textContent, /VC-zero.*0 lx.*0%/);
    assert.match(panel.textContent, /VC-boundary.*-273\.15 °C/);
    assert.match(panel.textContent, /VC-hot.*1000000\.00 °C/);
  }
});

test("unqualified devices stub never claims online or green", async () => {
  const stub = { devices: ["ccu", "pc", "vc", "psu"].map(id => ({ id, online: true })) };
  const h = harness({ "/devices": stub, "/network": { bus: "fault", pc_count: 0, vc_count: 0, pcs: [], vcs: [] } });
  await h.start();
  const legacyHealth = h.el.children[1].children[0];
  assert.match(legacyHealth.textContent, /status_unavailable/);
  assert.doesNotMatch(legacyHealth.textContent, /status_online|ccu|psu/);
  assert.equal(h.all(legacyHealth).some(node => node.className === "status-ok"), false);
  assert.doesNotMatch(h.el.children[1].children[1].textContent, /network observations/);
  assert.equal(h.calls.some(call => call.options.method), false);
});

test("network and fault evidence expire, refresh and fence hidden or departed reads", async () => {
  const network = (serial, online) => ({ bus: online ? "ok" : "degraded", pc_count: 1, vc_count: 0,
    wc_faults: [], pcs: [{ serial, online, fault_flags: [] }], vcs: [] });
  const h = harness({ "/network": network("FIRST", true) });
  h.context.renderNetwork = (node, value) => { node.textContent = value.pcs[0]?.serial || "empty"; };
  await h.start();
  const net = h.el.children[1].children[1], faults = h.el.children[1].children[2];
  const button = h.all(net).find(node => node.tag === "button");
  assert.match(net.textContent, /FIRST/);
  await h.advance(6000); assert.doesNotMatch(net.textContent, /FIRST/);
  assert.match(net.textContent, /status_unavailable/); assert.match(faults.textContent, /status_unavailable/);
  h.routes["/network"] = network("SECOND", false); button.listeners.click(); await h.flush();
  assert.match(net.textContent, /SECOND/); assert.match(faults.textContent, /PC SECOND: status_offline/);
  const pending = deferred(); h.routes["/network"] = pending.promise; button.listeners.click(); await h.flush();
  assert.doesNotMatch(net.textContent, /SECOND/);
  h.visibility(true); assert.equal(button.disabled, true);
  h.routes["/network"] = network("RETURN", true); h.visibility(false); await h.flush();
  assert.match(net.textContent, /RETURN/); assert.doesNotMatch(faults.textContent, /SECOND/);
  pending.resolve(network("STALE", true)); await h.flush(); assert.doesNotMatch(net.textContent, /STALE/);
  const departed = deferred(); h.routes["/network"] = departed.promise; button.listeners.click(); await h.flush();
  h.context.location.hash = "#history"; departed.resolve(network("LATE", true)); await h.flush();
  assert.doesNotMatch(net.textContent, /LATE/);
  assert.equal(h.calls.some(call => call.options.method), false);
});

test("initial network request is cancelled across hide and resume", async () => {
  const first = deferred(); let calls = 0;
  const network = serial => ({ bus: "degraded", pc_count: 1, vc_count: 0, wc_faults: [],
    pcs: [{ serial, online: false, fault_flags: [] }], vcs: [] });
  const h = harness({ "/network": () => ++calls === 1 ? first.promise : network("RESUMED") });
  const loading = h.run("loadDiagnostics()"); await h.flush();
  assert.equal(calls, 1);
  h.visibility(true); h.visibility(false); await h.flush();
  assert.match(h.text(), /PC RESUMED: status_offline/);
  first.resolve(network("OLD")); await h.flush(); await loading;
  assert.doesNotMatch(h.text(), /PC OLD/);
  assert.equal(h.calls.some(call => call.options.method), false);
});

test("network count inconsistencies never assert fault absence but retain reported faults", async () => {
  const base = { bus: "ok", pc_count: 0, vc_count: 0, wc_faults: [], pcs: [], vcs: [] };
  for (const patch of [{ pc_count: 1 }, { vc_count: 2 }, { pc_count: -1 }, { pc_count: "0" },
    { pc_count: null }, { vc_count: 1.5 }, { pc_count: 0, pcs: [{ serial: "P", online: true, fault_flags: [] }] }]) {
    const h = harness({ "/network": { ...base, ...patch } }); await h.start();
    const panel = h.el.children[1].children[2];
    assert.match(panel.textContent, /status_unavailable/);
    assert.doesNotMatch(panel.textContent, /diagnostics_no_reported_faults/);
  }
  const h = harness({ "/network": { ...base, pc_count: 1, wc_faults: ["rs485"] } });
  await h.start();
  assert.match(h.el.children[1].children[2].textContent, /fault_wc_rs485/);
  assert.match(h.el.children[1].children[2].textContent, /status_unavailable/);
  assert.match(h.el.children[1].children[1].textContent, /diagnostics_topology_freshness/);
});

test("Diagnostics reads every WC fault from the actual network schema", async () => {
  const h = harness({ "/network": { wc_faults: ["rs485", "config_flash", "oled", "buzzer", "future_fault"],
    pcs: [{ serial: "PC1", online: false, fault_flags: ["leak"] }],
    vcs: [{ serial: "VC1", online: true, fault_flags: ["valve"] }] } });
  await h.start();
  for (const text of ["fault_wc_rs485", "WC: config_flash", "WC: oled", "WC: buzzer", "WC: future_fault",
    "PC PC1: status_offline", "PC PC1: fault_pc_leak", "VC VC1: fault_vc_valve"]) assert.ok(h.text().includes(text), text);
  assert.doesNotMatch(h.text(), /diagnostics_no_reported_faults/);
});

test("missing or malformed fault evidence is unavailable, never a clean fault report", async () => {
  for (const network of [null, {}, { wc_fault_rs485: false, pcs: [], vcs: [] },
    { wc_faults: "rs485", pcs: [], vcs: [] }, { wc_faults: [null], pcs: [], vcs: [] },
    { wc_faults: [], pcs: {}, vcs: [] }, { wc_faults: [], pcs: [null], vcs: [] },
    { wc_faults: [], pcs: [{ online: true, fault_flags: "leak" }], vcs: [] }]) {
    const h = harness({ "/network": network });
    await h.start();
    const faults = h.el.children[1].children[2].textContent;
    assert.match(faults, /status_unavailable/);
    assert.doesNotMatch(faults, /diagnostics_no_reported_faults|status_offline/);
  }
});

test("partial malformed fault evidence preserves reported WC faults with an unavailable warning", async () => {
  const h = harness({ "/network": { wc_faults: ["rs485"], pcs: null, vcs: [] } });
  await h.start();
  const faults = h.el.children[1].children[2].textContent;
  assert.match(faults, /fault_wc_rs485/);
  assert.match(faults, /status_unavailable/);
  assert.doesNotMatch(faults, /diagnostics_no_reported_faults/);
});

test("fault details keep exact raw code, source and supplied device identity", async () => {
  const h = harness({ "/network": { wc_faults: [],
    pcs: [{ serial: "PC1", online: true, fault_flags: ["leak"] }],
    vcs: [{ serial: "VC1", online: true, fault_flags: ["valve"] }] } }, { english: true });
  await h.start();
  const details = h.el.children[1].children[2].children[3];
  assert.equal(details.tag, "ul"); assert.equal(details.children.length, 2);
  const text = details.textContent;
  for (const expected of ["Source: PC", "Raw code: leak", "Device identity: PC1",
    "Source: VC", "Raw code: valve", "Device identity: VC1", "Kind: Fault flag"]) assert.ok(text.includes(expected), expected);
  assert.equal(details.children.every(li => li.tag === "li" && li.children.length === 0), true);
  assert.doesNotMatch(text, /identity unavailable/);
});

test("WC faults show an explicit identity-unavailable marker without inventing a device", async () => {
  const h = harness({ "/network": { wc_faults: ["config_flash"], pcs: [], vcs: [] } }, { english: true });
  await h.start();
  const text = h.el.children[1].children[2].children[3].textContent;
  assert.match(text, /Source: WC/); assert.match(text, /Raw code: config_flash/);
  assert.match(text, /Device identity: identity unavailable/);
  assert.doesNotMatch(text, /Device identity: WC|Device identity: WC1|Device identity: undefined/);
});

test("known device offline and its fault flag coexist as separate typed evidence", async () => {
  const h = harness({ "/network": { wc_faults: [],
    pcs: [{ serial: "PC1", online: false, fault_flags: ["leak"] }], vcs: [] } });
  await h.start();
  const panel = h.el.children[1].children[2];
  assert.match(panel.textContent, /PC PC1: status_offline/);
  assert.match(panel.textContent, /PC PC1: fault_pc_leak/);
  const details = panel.children[3];
  assert.equal(details.children.length, 2);
  const kinds = details.children.map(li => li.textContent);
  assert.ok(kinds.some(item => /diagnostics_fault_kind: diagnostics_fault_kind_offline/.test(item) &&
    !/diagnostics_fault_code:/.test(item)));
  assert.ok(kinds.some(item => /diagnostics_fault_kind: diagnostics_fault_kind_fault/.test(item) &&
    /diagnostics_fault_code: leak/.test(item)));
  assert.equal(kinds.every(item => /diagnostics_fault_device: PC1/.test(item)), true);
});

test("malformed device identity types stay unavailable and are never rendered as evidence", async () => {
  for (const network of [
    { wc_faults: [], pcs: [{ serial: 42, online: true, fault_flags: ["leak"] }], vcs: [] },
    { wc_faults: [], pcs: [], vcs: [{ serial: null, online: false, fault_flags: [] }] },
  ]) {
    const h = harness({ "/network": network }); await h.start();
    const panel = h.el.children[1].children[2];
    assert.match(panel.textContent, /status_unavailable/);
    assert.doesNotMatch(panel.textContent, /diagnostics_no_reported_faults/);
    const details = panel.children[3];
    assert.ok(!details || !/Device identity: 42|Device identity: null|Device identity: undefined/.test(details.textContent));
  }
});

test("hostile fault codes and identities render as text, not markup", async () => {
  const code = "</li><script>alert(1)</script>", serial = "<img src=x onerror=alert(1)>";
  const h = harness({ "/network": { wc_faults: [],
    pcs: [{ serial, online: true, fault_flags: [code] }], vcs: [] } });
  await h.start();
  const details = h.el.children[1].children[2].children[3];
  const item = details.children.find(li => li.textContent.includes(code));
  assert.ok(item); assert.equal(item.children.length, 0);
  assert.match(item.textContent, /diagnostics_fault_device: <img src=x onerror=alert\(1\)>/);
  assert.equal(h.find("script"), undefined);
  assert.equal(h.find("img"), undefined);
});

test("rendering fault details performs no mutation requests", async () => {
  const h = harness({ "/network": { wc_faults: ["rs485"],
    pcs: [{ serial: "PC1", online: false, fault_flags: ["leak"] }],
    vcs: [{ serial: "VC1", online: true, fault_flags: ["valve"] }] } });
  await h.start(); await h.refresh();
  assert.ok(h.calls.length > 0);
  assert.ok(h.calls.every(call => call.options.method === undefined));
  assert.equal(h.calls.some(call => /clear|reset|recover|resume|arm|operations/i.test(call.url)), false);
  assert.equal(h.calls.filter(call => /fault-acks/.test(call.url)).every(call => call.options.method === undefined), true);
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
    assert.ok(bad.calls.length <= 8);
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
  assert.equal(h.calls.find(call => call.url.endsWith("/control/readiness")).options.signal.aborted, true);
  stuck.resolve(ready()); await h.flush(); await h.emit(); await h.advance(30000);
  assert.equal(h.text(), before); assert.equal(h.find("button").listeners.click, undefined);
});

test("hash departure before router cleanup blocks diagnostics follow-up and publication", async () => {
  for (const endpoint of ["/config/owner", "/network"]) {
    const pending = deferred(), h = harness({ [endpoint]: pending.promise });
    const loading = h.run("loadDiagnostics()"); await h.flush();
    h.context.location.hash = "#system-checks";
    const count = h.calls.length, before = h.text();
    pending.resolve(endpoint === "/config/owner" ? owner() : { wc_faults: ["late"], pcs: [], vcs: [] });
    await loading; await h.flush();
    assert.equal(h.calls.length, count); assert.equal(h.text(), before);
    assert.ok(h.calls.every(call => !call.options.method));
    h.run("leaveDiagnostics()");
  }
});

test("checks navigation is available during pending reads and does not mutate", async () => {
  const pending = deferred(), h = harness({ "/network": pending.promise }, { english: true });
  const loading = h.run("loadDiagnostics()"); await h.flush();
  const link = h.all().find(node => node.tag === "a" && node.href === "#system-checks");
  assert.equal(link.textContent, "Open system checks (navigation only)");
  const signal = h.calls.find(call => call.url.endsWith("/network")).options.signal;
  h.run("leaveDiagnostics()"); await loading;
  assert.equal(signal.aborted, true);
  pending.resolve({ wc_faults: ["late"], pcs: [], vcs: [] }); await h.flush();
  assert.doesNotMatch(h.text(), /WC: late/);
  assert.ok(h.calls.every(call => !call.options.method));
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
  assert.match(h.lookupResult().textContent, /history_phase_terminal \/ history_outcome_uncertain/);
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
    await h.flush(); const before = h.calls.length; pending.resolve(retainedRecord()); await old;
    assert.equal(h.calls.length, before, action);
    if (action === "supersede") assert.match(h.lookupResult().textContent, /history_operation_id\n2/);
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

/* Informational fault acknowledgement: a durable marker and one explicit POST,
 * never a clear, bulk action, or hidden/downgraded fault. */
const ackEntry = (source, serial, code, acked_us = "500") => source === "wc"
  ? { source, code, acked_us } : { source, serial, code, acked_us };
const faultPanel = h => h.el.children[1].children[2];
const faultDetails = h => faultPanel(h).children[3];
const faultItems = h => faultDetails(h).children.filter(node => node.tag === "li");
const ackButtons = h => faultItems(h).flatMap(li => li.children.filter(node => node.tag === "button"));
const itemFor = (h, needle) => faultItems(h).find(li => li.textContent.includes(needle));
const ackNetwork = { wc_faults: ["rs485"], pc_count: 1, vc_count: 1,
  pcs: [{ serial: "7", online: true, fault_flags: ["leak"] }], vcs: [{ serial: "9", online: true, fault_flags: ["valve"] }] };

test("acknowledged fault keeps every detail and shows a valid owner ack time", async () => {
  const h = harness({ "/network": ackNetwork, "/diagnostics/fault-acks": { acks: [
    ackEntry("wc", null, "rs485", "123456"), ackEntry("pc", "7", "leak", "999"),
    ackEntry("vc", "9", "valve", "not-a-time")] } });
  await h.start();
  const wc = itemFor(h, "diagnostics_fault_code: rs485");
  assert.ok(wc); assert.equal(wc.className, "status-err");
  assert.match(wc.textContent, /diagnostics_fault_ack_acknowledged/);
  assert.match(wc.textContent, /123456/);
  assert.match(wc.textContent, /diagnostics_fault_identity_unavailable/);
  const pc = itemFor(h, "diagnostics_fault_code: leak");
  assert.match(pc.textContent, /diagnostics_fault_device: 7/);
  assert.match(pc.textContent, /999/);
  const vc = itemFor(h, "diagnostics_fault_code: valve");
  assert.match(vc.textContent, /diagnostics_fault_ack_time_unknown/);
  assert.doesNotMatch(vc.textContent, /diagnostics_fault_ack_time:/);
  assert.equal(ackButtons(h).length, 0);
  assert.match(h.text(), /diagnostics_fault_ack_notice/);
});

test("unavailable ack list never presents an unacknowledged fault as fact", async () => {
  for (const acks of [new Error("offline"), { httpStatus: 503, error: "unready" }, undefined]) {
    const h = harness({ "/network": ackNetwork, "/diagnostics/fault-acks": acks });
    await h.start();
    assert.match(faultPanel(h).textContent, /diagnostics_fault_ack_unavailable/);
    assert.doesNotMatch(faultPanel(h).textContent, /diagnostics_fault_ack_acknowledged|unacknowledged/i);
    assert.equal(ackButtons(h).length, 0);
    assert.match(faultPanel(h).textContent, /diagnostics_fault_code: leak/);
    assert.match(faultPanel(h).textContent, /fault_wc_rs485/);
  }
});

test("acknowledgements join only the exact source, serial and code", async () => {
  const h = harness({ "/network": {
    wc_faults: ["rs485"], pc_count: 2, vc_count: 1,
    pcs: [{ serial: "7", online: true, fault_flags: ["leak", "valve"] },
      { serial: "8", online: true, fault_flags: ["leak"] }],
    vcs: [{ serial: "9", online: true, fault_flags: ["valve"] }] },
  "/diagnostics/fault-acks": { acks: [
    ackEntry("wc", null, "rs485", "1"),
    ackEntry("pc", "7", "leak", "2"),
    ackEntry("pc", "7", "config_storage", "3"),
    ackEntry("pc", "8", "config_storage", "4"),
    ackEntry("pc", "9", "leak", "5"),
    ackEntry("vc", "9", "valve", "6"),
  ] } });
  await h.start();
  const pc7leak = faultItems(h).find(li => /diagnostics_fault_device: 7/.test(li.textContent) &&
    /diagnostics_fault_code: leak/.test(li.textContent));
  const pc7valve = faultItems(h).find(li => /diagnostics_fault_device: 7/.test(li.textContent) &&
    /diagnostics_fault_code: valve/.test(li.textContent));
  const pc8leak = faultItems(h).find(li => /diagnostics_fault_device: 8/.test(li.textContent) &&
    /diagnostics_fault_code: leak/.test(li.textContent));
  const vc9valve = faultItems(h).find(li => /diagnostics_fault_device: 9/.test(li.textContent) &&
    /diagnostics_fault_code: valve/.test(li.textContent));
  assert.match(pc7leak.textContent, /diagnostics_fault_ack_acknowledged/);
  assert.match(vc9valve.textContent, /diagnostics_fault_ack_acknowledged/);
  assert.match(itemFor(h, "diagnostics_fault_code: rs485").textContent, /diagnostics_fault_ack_acknowledged/);
  assert.doesNotMatch(pc7valve.textContent, /diagnostics_fault_ack_acknowledged/);
  assert.match(pc7valve.textContent, /diagnostics_fault_ack_action/);
  assert.match(pc8leak.textContent, /diagnostics_fault_ack_action/);
});

test("one exact ack POST reconciles the key list after topology", async () => {
  const bodies = [];
  let acks = [];
  const h = harness({ "/network": ackNetwork,
    "/diagnostics/fault-acks": () => ({ acks }),
    "/diagnostics/fault-acks/ack": options => { bodies.push(JSON.parse(options.body)); acks = [ackEntry("pc", "7", "leak", "555")]; return { ok: true, acked_us: "555" }; } });
  await h.start();
  const li = itemFor(h, "diagnostics_fault_code: leak");
  const button = li.children.find(node => node.tag === "button");
  button.listeners.click(); await h.flush();
  const posts = h.calls.filter(call => call.options.method === "POST");
  assert.equal(posts.length, 1);
  assert.equal(posts[0].url, "/api/v1/diagnostics/fault-acks/ack");
  assert.deepEqual(bodies, [{ source: "pc", serial: "7", code: "leak" }]);
  const updated = itemFor(h, "diagnostics_fault_code: leak");
  assert.match(updated.textContent, /diagnostics_fault_ack_acknowledged/);
  assert.match(updated.textContent, /555/);
  assert.match(updated.textContent, /diagnostics_fault_code: leak/);
  assert.equal(updated.children.some(node => node.tag === "button"), false);
  button.listeners.click(); await h.flush();
  assert.equal(h.calls.filter(call => call.options.method === "POST").length, 1);
  assert.match(itemFor(h, "diagnostics_fault_code: valve").textContent, /diagnostics_fault_ack_action/);
});

test("WC acknowledgement omits the serial and still posts exactly once", async () => {
  const bodies = [];
  let acks = [];
  const h = harness({ "/network": ackNetwork, "/diagnostics/fault-acks": () => ({ acks }),
    "/diagnostics/fault-acks/ack": options => { bodies.push(JSON.parse(options.body)); acks = [ackEntry("wc", null, "rs485", "10")]; return { ok: true, acked_us: "10" }; } });
  await h.start();
  const li = itemFor(h, "diagnostics_fault_code: rs485");
  li.children.find(node => node.tag === "button").listeners.click(); await h.flush();
  assert.deepEqual(bodies, [{ source: "wc", code: "rs485" }]);
  assert.equal("serial" in bodies[0], false);
  assert.match(itemFor(h, "diagnostics_fault_code: rs485").textContent, /diagnostics_fault_ack_acknowledged/);
});

test("ack failure keeps the fault and its prior state with a typed status error", async () => {
  for (const [httpStatus, key] of [[400, "diagnostics_fault_ack_error_request"],
    [409, "diagnostics_fault_ack_error_conflict"], [503, "diagnostics_fault_ack_error_unavailable"]]) {
    const h = harness({ "/network": ackNetwork, "/diagnostics/fault-acks": { acks: [] },
      "/diagnostics/fault-acks/ack": { httpStatus, error: "rejected" } });
    await h.start();
    const li = itemFor(h, "diagnostics_fault_code: leak");
    const button = li.children.find(node => node.tag === "button");
    button.listeners.click(); await h.flush();
    const updated = itemFor(h, "diagnostics_fault_code: leak");
    assert.match(updated.textContent, new RegExp(key));
    assert.match(updated.textContent, new RegExp("HTTP " + httpStatus));
    assert.match(updated.textContent, /diagnostics_fault_code: leak/);
    assert.doesNotMatch(updated.textContent, /diagnostics_fault_ack_acknowledged/);
    if (httpStatus === 400) assert.equal(updated.children.find(node => node.tag === "button").disabled, false);
    else { assert.match(updated.textContent, /diagnostics_fault_ack_uncertain/); assert.equal(updated.children.some(node => node.tag === "button"), false); }
    assert.equal(h.calls.filter(call => call.options.method === "POST").length, 1);
  }
});

test("ack completion reconciles replaced rows after refresh and expiry", async () => {
  for (const outcome of ["success", "failure"]) {
    const pending = deferred();
    const h = harness({ "/network": ackNetwork, "/diagnostics/fault-acks": { acks: [] },
      "/diagnostics/fault-acks/ack": pending.promise });
    await h.start();
    const old = itemFor(h, "diagnostics_fault_code: leak").children.find(node => node.tag === "button");
    old.listeners.click(); await h.flush();
    const net = h.el.children[1].children[1];
    h.all(net).find(node => node.tag === "button").listeners.click(); await h.flush();
    let updated = itemFor(h, "diagnostics_fault_code: leak");
    assert.match(updated.textContent, /diagnostics_fault_ack_pending/);
    assert.equal(updated.children.some(node => node.tag === "button"), false);
    if (outcome === "success") { h.routes["/diagnostics/fault-acks"] = { acks: [ackEntry("pc", "7", "leak", "987")] }; pending.resolve({ ok: true, acked_us: "987" }); }
    else pending.resolve({ httpStatus: 503, error: "unavailable" });
    await h.flush();
    updated = itemFor(h, "diagnostics_fault_code: leak");
    assert.match(updated.textContent, outcome === "success" ? /diagnostics_fault_ack_acknowledged.*987/ : /diagnostics_fault_ack_error_unavailable/);
    old.listeners.click(); await h.flush();
    assert.equal(h.calls.filter(call => call.options.method === "POST").length, 1);
  }
  const pending = deferred();
  const h = harness({ "/network": ackNetwork, "/diagnostics/fault-acks": { acks: [] },
    "/diagnostics/fault-acks/ack": pending.promise });
  await h.start();
  await h.advance(5000);
  itemFor(h, "diagnostics_fault_code: leak").children.find(node => node.tag === "button").listeners.click();
  await h.advance(1000);
  h.routes["/diagnostics/fault-acks"] = { acks: [ackEntry("pc", "7", "leak", "999")] };
  pending.resolve({ ok: true, acked_us: "999" }); await h.flush();
  assert.match(itemFor(h, "diagnostics_fault_code: leak").textContent, /diagnostics_fault_ack_acknowledged.*999/);
});

test("malformed and duplicate ack data is ignored as unavailable", async () => {
  for (const body of [
    { acks: [ackEntry("wc", null, "rs485", "1"), ackEntry("wc", null, "rs485", "2")] },
    { acks: [ackEntry("pc", "7", "leak", "1"), ackEntry("pc", "7", "leak", "2")] },
    { acks: [{ source: "zz", code: "rs485", acked_us: "1" }] },
    { acks: [{ source: "wc", serial: "7", code: "rs485", acked_us: "1" }] },
    { acks: [{ source: "pc", code: "leak", acked_us: "1" }] },
    { acks: [{ source: "pc", serial: "", code: "leak", acked_us: "1" }] },
    { acks: [{ source: "pc", serial: "7", code: "", acked_us: "1" }] },
    { acks: [{ source: "pc", serial: "7", code: "leak", acked_us: "1" }, null] },
    { acks: "not-a-list" }, {},
  ]) {
    const h = harness({ "/network": ackNetwork, "/diagnostics/fault-acks": body });
    await h.start();
    assert.match(faultPanel(h).textContent, /diagnostics_fault_ack_unavailable/);
    assert.doesNotMatch(faultPanel(h).textContent, /diagnostics_fault_ack_acknowledged/);
    assert.equal(ackButtons(h).length, 0);
  }
});

test("acknowledgement makes no clear, bulk or unrelated mutation request", async () => {
  const h = harness({ "/network": ackNetwork, "/diagnostics/fault-acks": { acks: [] },
    "/diagnostics/fault-acks/ack": { acked_us: "1" } });
  await h.start();
  itemFor(h, "diagnostics_fault_code: leak").children.find(node => node.tag === "button").listeners.click();
  await h.flush();
  assert.deepEqual(h.calls.filter(call => call.options.method).map(call => call.url),
    ["/api/v1/diagnostics/fault-acks/ack"]);
  assert.equal(h.calls.some(call => /fault-acks\/(clear|ack-all|bulk)|clear|reset|recover|resume|arm|operations/i.test(call.url)), false);
});

test("teardown aborts an in-flight ack and ignores its late response", async () => {
  const pending = deferred();
  const h = harness({ "/network": ackNetwork, "/diagnostics/fault-acks": { acks: [] },
    "/diagnostics/fault-acks/ack": () => pending.promise });
  await h.start();
  const li = itemFor(h, "diagnostics_fault_code: leak");
  li.children.find(node => node.tag === "button").listeners.click(); await h.flush();
  const signal = h.calls.filter(call => call.options.method === "POST").at(-1).options.signal;
  assert.equal(signal.aborted, false);
  h.run("leaveDiagnostics()");
  assert.equal(signal.aborted, true);
  pending.resolve({ acked_us: "42" }); await h.flush();
  assert.doesNotMatch(li.textContent, /diagnostics_fault_ack_acknowledged/);
  assert.match(li.textContent, /diagnostics_fault_ack_pending/);
});

test("teardown also aborts and ignores a late ack list", async () => {
  const pending = deferred();
  const h = harness({ "/network": ackNetwork, "/diagnostics/fault-acks": pending.promise });
  const loading = h.run("loadDiagnostics()"); await h.flush();
  const listCall = h.calls.find(call => call.url.includes("/diagnostics/fault-acks"));
  h.run("leaveDiagnostics()");
  assert.equal(listCall.options.signal.aborted, true);
  pending.resolve({ acks: [ackEntry("pc", "7", "leak", "5")] }); await loading; await h.flush();
  assert.doesNotMatch(h.text(), /diagnostics_fault_ack_acknowledged/);
});

test("malformed POST responses fence replay across refresh and route reload", async () => {
  for (const response of [{}, { ok: false }, { ok: "true" }, null]) {
    const h = harness({ "/network": ackNetwork, "/diagnostics/fault-acks": { acks: [] },
      "/diagnostics/fault-acks/ack": response });
    await h.start();
    itemFor(h, "diagnostics_fault_code: leak").children.find(node => node.tag === "button").listeners.click();
    await h.flush();
    assert.match(itemFor(h, "diagnostics_fault_code: leak").textContent, /diagnostics_fault_ack_uncertain/);
    await h.start();
    assert.match(itemFor(h, "diagnostics_fault_code: leak").textContent, /diagnostics_fault_ack_uncertain/);
    assert.equal(h.calls.filter(call => call.options.method === "POST").length, 1);
  }
});

test("stale ack read cannot publish across a concurrent POST", async () => {
  const pendingList = deferred(), pendingPost = deferred(); let reads = 0;
  const h = harness({ "/network": ackNetwork, "/diagnostics/fault-acks": () => ++reads === 2 ? pendingList.promise : { acks: [] },
    "/diagnostics/fault-acks/ack": pendingPost.promise });
  await h.start();
  itemFor(h, "diagnostics_fault_code: leak").children.find(node => node.tag === "button").listeners.click();
  await h.flush();
  h.all(h.el.children[1].children[1]).find(node => node.tag === "button").listeners.click(); await h.flush();
  pendingPost.resolve({ ok: true }); await h.flush();
  pendingList.resolve({ acks: [ackEntry("pc", "7", "leak", "123")] }); await h.flush();
  assert.doesNotMatch(itemFor(h, "diagnostics_fault_code: leak").textContent, /diagnostics_fault_ack_acknowledged/);
  assert.equal(h.calls.filter(call => call.options.method === "POST").length, 1);
});

test("partial malformed topology never authorizes acknowledgment", async () => {
  const h = harness({ "/network": { ...ackNetwork, pc_count: 99, vc_count: 1 }, "/diagnostics/fault-acks": { acks: [] } });
  await h.start();
  assert.match(faultPanel(h).textContent, /diagnostics_fault_code: leak/);
  assert.equal(ackButtons(h).length, 0);
});

test("localized ambiguous outcomes retain independent stored-key evidence and replay fence", async () => {
  const wording = {
    en: { stored: "Stored acknowledgment for this key (not proof for this occurrence)",
      uncertain: "Previous request outcome unknown; replay is blocked only until a full page reload and is not blocked in other tabs. A stored key cannot resolve which occurrence was acknowledged.",
      generic: "Acknowledgment response unavailable or invalid; outcome unconfirmed",
      unavailable: "Acknowledgment received an unavailable response; outcome unconfirmed (HTTP 503)" },
    ru: { stored: "Сохранено подтверждение для этого ключа (не доказательство для текущего случая)",
      uncertain: "Результат предыдущего запроса неизвестен; повтор заблокирован только до полной перезагрузки страницы и не заблокирован в других вкладках. Ключ не определяет подтверждённый случай.",
      generic: "Ответ на запрос подтверждения недоступен или некорректен; результат не подтверждён",
      unavailable: "На запрос подтверждения получен ответ о недоступности; результат не подтверждён (HTTP 503)" },
  };
  for (const locale of ["en", "ru"]) for (const outcome of ["503", "lost", "malformed"]) {
    let acks = [];
    const response = outcome === "503" ? { httpStatus: 503 } : outcome === "lost" ? new Error("lost") : { ok: false };
    const h = harness({ "/network": ackNetwork, "/diagnostics/fault-acks": () => ({ acks }),
      "/diagnostics/fault-acks/ack": () => { acks = [ackEntry("pc", "7", "leak", "123")]; return response; } }, { english: true });
    h.run("currentLocale = '" + locale + "'");
    await h.start();
    const item = () => faultItems(h).find(node => node.textContent.includes("leak"));
    item().children.find(node => node.tag === "button").listeners.click(); await h.flush();
    const text = item().textContent;
    assert.ok(text.includes(wording[locale].stored), locale + " " + outcome);
    assert.ok(text.includes(wording[locale].uncertain), locale + " " + outcome);
    assert.ok(text.includes("123\n \u2014 " + wording[locale].uncertain), locale + " " + outcome);
    assert.ok(text.includes(outcome === "503" ? wording[locale].unavailable : wording[locale].generic), locale + " " + outcome);
    assert.match(text, /123/);
    assert.equal(item().children.some(node => node.tag === "button"), false);
    assert.equal(h.calls.filter(call => call.options.method === "POST").length, 1);
  }
});

test("pending POST and later stored-key observation are independently visible", async () => {
  const pending = deferred(); let acks = [];
  const h = harness({ "/network": ackNetwork, "/diagnostics/fault-acks": () => ({ acks }),
    "/diagnostics/fault-acks/ack": pending.promise });
  await h.start();
  itemFor(h, "diagnostics_fault_code: leak").children.find(node => node.tag === "button").listeners.click(); await h.flush();
  acks = [ackEntry("pc", "7", "leak", "456")];
  h.all(h.el.children[1].children[1]).find(node => node.tag === "button").listeners.click(); await h.flush();
  const item = itemFor(h, "diagnostics_fault_code: leak");
  assert.match(item.textContent, /diagnostics_fault_ack_acknowledged.*456/);
  assert.match(item.textContent, /diagnostics_fault_ack_pending/);
  assert.match(item.textContent, /456\n \u2014 diagnostics_fault_ack_pending/);
  assert.equal(item.children.some(node => node.tag === "button"), false);
  pending.resolve({ ok: false }); await h.flush();
});
