const { test } = require("node:test");
const assert = require("node:assert/strict");
const vm = require("node:vm");
const fs = require("node:fs");
const path = require("node:path");

// Labels and deliberate dialog choices are exercised, not bypassed by direct handler calls.
class Element {
  constructor(tag, document) { this.tag = tag; this.tagName = tag.toUpperCase(); this.document = document; this.children = []; this.listeners = {}; this.value = ""; this.ownText = ""; }
  appendChild(child) { child.parentNode = this; this.children.push(child); return child; }
  setAttribute(name, value) { this[name] = value; }
  getAttribute(name) { return this[name] ?? null; }
  addEventListener(name, fn) { this.listeners[name] = fn; }
  set textContent(value) { this.ownText = String(value); this.children = []; }
  get textContent() { return this.ownText; }
  set innerHTML(value) { this.children = []; }
  get innerHTML() { return ""; }
  remove() { if (this.parentNode) this.parentNode.children = this.parentNode.children.filter(child => child !== this); this.parentNode = null; }
  focus() { this.document.activeElement = this; }
  querySelector(selector) { return this.querySelectorAll(selector)[0] || null; }
  querySelectorAll(selector) {
    const nodes = [];
    const visit = node => { for (const child of node.children) { if (["button", "input", "select", "textarea"].includes(child.tag) || (child.tag === "a" && child.href !== undefined) || child.tabIndex !== undefined) nodes.push(child); visit(child); } };
    visit(this); return nodes;
  }
  show() { this.open = true; }
  close() { this.open = false; }
}
const revision = "18446744073709551614";
const runView = (phase = "open", patch = {}) => ({ state_unavailable: false, run: {
  phase, revoked: phase === "revoked", owned: phase === "open", closed: phase === "closed",
  closed_eligibility: phase === "closed", config_revision: revision,
  close: { desired_enable_on_restart: false }, ...patch,
} });
const ledger = (patch = {}) => ({ source: "owner", read_only: true, readable: true, budget: {
  profile_known: true, ready: true, tank_known: true, uncertain: false, lifetime_charge_saturated: false,
  profile_id: revision, capacity_ul: "18446744073709551615", protected_reserve_ul: "9007199254740993",
  inventory_ul: "18446744073709551614", conservative_inventory_ul: "18446744073709551614",
  spendable_ul: "18437736874454810621", lifetime_conservative_charge_ul: "9007199254740995",
  high_water_id: revision, ...patch,
} });
const flush = async () => { for (let i = 0; i < 40; ++i) await Promise.resolve(); };
async function harness({ handler, section = "control", liveBase, storage = new Map() } = {}) {
  const document = { hidden: false }, root = new Element("div", document), shell = new Element("div", document), calls = [];
  const documentListeners = new Map();
  const windowListeners = new Map();
  const window = { addEventListener: (name, fn) => { if (!windowListeners.has(name)) windowListeners.set(name, new Set()); windowListeners.get(name).add(fn); },
    removeEventListener: (name, fn) => windowListeners.get(name)?.delete(fn) };
  document.addEventListener = (name, fn) => { if (!documentListeners.has(name)) documentListeners.set(name, new Set()); documentListeners.get(name).add(fn); };
  document.removeEventListener = (name, fn) => documentListeners.get(name)?.delete(fn);
  document.createElement = tag => new Element(tag, document);
  document.getElementById = () => root;
  let now = 0, fresh = true;
  const listeners = new Set();
  const timers = new Map(); let timerId = 0;
  const context = vm.createContext({ console, AbortController, crypto: require("node:crypto").webcrypto,
    localStorage: { getItem: key => storage.get(key) ?? null, setItem: (key, value) => storage.set(key, value), removeItem: key => storage.delete(key) },
    document, window,
    setState: () => {}, state: {},
    snapshotFresh: () => fresh, performance: { now: () => now },
    subscribe: fn => { listeners.add(fn); return () => listeners.delete(fn); },
    setTimeout: fn => { timers.set(++timerId, fn); return timerId; }, clearTimeout: id => timers.delete(id),
    fetch: async (url, options = {}) => {
      const call = { path: url.replace("/api/v1", ""), body: options.body && JSON.parse(options.body) };
      calls.push(call);
      if (liveBase) return fetch(liveBase + url, { ...options, signal: AbortSignal.timeout(5000) });
      const result = handler && await handler(call, options);
      const body = result === undefined ? (call.path.startsWith("/config/owner/zones?") ? { available: true, revision, offset: 0, total: 0, zones: [], next_offset: null } :
        call.path === "/config/owner" ? { attached: true, available: true, durable: true, revision } :
        call.path === "/control/run" ? runView() : call.path === "/operations/authority" ? { identity: "a".repeat(32) } : call.path === "/maintenance" ? ledger() :
          { transition_acknowledged: true, reason: "ok" }) : result;
      return { ok: !body.httpStatus, status: body.httpStatus || 200, json: async () => body.responseBody || body };
    },
  });
  for (const file of ["i18n.js", "api.js", "components/safety-controls.js", "sections/watering.js", "sections/control.js", "sections/maintenance.js"]) {
    vm.runInContext(fs.readFileSync(path.join(__dirname, "..", "js", file), "utf8"), context, { filename: file });
  }
  context.shell = shell;
  vm.runInContext("renderSafetyControls(shell)", context);
  await vm.runInContext(section === "control" ? "loadControl()" : "loadMaintenance()", context);
  await flush();
  const all = () => {
    const nodes = [];
    const visit = n => { nodes.push(n); n.children.forEach(visit); };
    visit(root); visit(shell); return nodes;
  };
  const button = name => all().find(n => n.tag === "button" && n.textContent === (name === "Global ABORT" ? "ABORT ALL" : name));
  const input = name => all().find(n => n["aria-label"] === name);
  const click = async name => {
    const b = button(name); assert.ok(b, "missing button: " + name); assert.ok(!b.disabled, "disabled: " + name);
    await b.listeners.click(); await flush();
  };
  const choose = value => {
    const choice = input(typeof value === "boolean" ? "I explicitly choose to enable a new run" : "Desired enable on restart");
    assert.ok(choice, "explicit choice has an accessible label");
    if (typeof value === "boolean") choice.checked = value; else choice.value = value;
    choice.listeners.change();
  };
  return { root, calls, context, all, button, input, click, choose, storage,
    storageChanged: key => { for (const fn of windowListeners.get("storage") || []) fn({ key }); },
    visibility: async hidden => { document.hidden = hidden; for (const fn of documentListeners.get("visibilitychange") || []) fn(); await flush(); },
    runTimers: async () => { const pending = [...timers.values()]; timers.clear(); for (const fn of pending) fn(); await flush(); },
    disconnect: () => { fresh = false; for (const listener of listeners) listener(); },
    reconnect: async () => { fresh = true; context.state.snapshot = {}; for (const listener of listeners) listener(); await flush(); },
    expire: () => { now += 6000; for (const fn of [...timers.values()]) fn(); timers.clear(); },
    text: () => all().map(n => n.textContent).join("\n"), posts: () => calls.filter(c => c.body !== undefined) };
}

test("owner load makes no AUTO, raw output, legacy status or enable request", async () => {
  const h = await harness();
  assert.deepEqual(h.calls.map(c => c.path), ["/config/owner", "/config/owner", "/control/run", "/config/owner/zones?offset=0&expected_revision=" + revision]);
  assert.equal(h.posts().length, 0);
  assert.equal(h.all().some(n => n.type === "radio"), false);
  assert.ok(h.all().some(n => n.tag === "a" && n.href === "#watering"));
  assert.match(h.text(), /open/);
  assert.match(h.text(), new RegExp(revision));
});

const legacyControl = () => ({ mode: "auto", pump: { running: true }, valves: [
  { id: 1, open: true, available: false }, { id: 2, open: false, available: true }, { id: 3, open: null },
] });
const legacyHandler = c => c.path === "/config/owner" ? { attached: false, available: false, durable: false } :
  c.path === "/control" ? legacyControl() : c.path === "/network" ? { pcs: [{ active_pump: 1 }] } :
    c.path === "/watering/status" ? { active: false, accounted_ul: 0, doses_released: 0 } : undefined;

test("only explicit unattached owner facts reach legacy controls; unknown capability retains ABORT", async () => {
  for (const owner of [null, {}, { available: false, durable: false }, { attached: "false" },
    { httpStatus: 404 }, { httpStatus: 503 }]) {
    const h = await harness({ handler: c => c.path === "/config/owner" ? owner : undefined });
    assert.equal(h.calls.some(c => c.path === "/control"), false);
    assert.equal(h.all().some(n => n.type === "radio"), false);
    await h.click("Global ABORT");
    assert.deepEqual(h.posts(), [{ path: "/operations/abort", body: {} }]);
  }
});

test("attached but unavailable owner and contradictory capability never expose legacy outputs", async () => {
  for (const owner of [{ attached: true, available: false, durable: false },
    { attached: false, available: true, durable: true, revision }, { attached: false }]) {
    const h = await harness({ handler: c => c.path === "/config/owner" ? owner : undefined });
    assert.equal(h.calls.some(c => c.path === "/control"), false);
    assert.equal(h.button("Clean CLOSE").disabled, true);
    assert.equal(h.button("Explicit clean OPEN").disabled, true);
    assert.equal(h.posts().length, 0);
    await h.click("Global ABORT");
    assert.deepEqual(h.posts(), [{ path: "/operations/abort", body: {} }]);
  }
});

test("legacy unbounded starts and authority changes are disabled without mutation handlers", async () => {
  const h = await harness({ handler: legacyHandler });
  const blocked = h.all().filter(n => n.type === "radio" || n.tag === "select" ||
    (n.tag === "button" && n.textContent === "Open"));
  assert.equal(blocked.length, 8);
  for (const n of blocked) {
    assert.equal(n.disabled, true);
    assert.equal(n.listeners.change, undefined);
    if (n.listeners.click) await n.listeners.click();
  }
  assert.match(h.text(), /legacy API does not enforce bounded owner-controlled operation/);
  assert.equal(h.posts().length, 0);
});

test("legacy protective stops use explicit false payloads even when availability is false", async () => {
  const h = await harness({ handler: legacyHandler });
  await h.click("Stop");
  await h.click("Close");
  assert.deepEqual(h.posts(), [{ path: "/control/pump", body: { run: false } },
    { path: "/control/valves", body: { id: 1, open: false } }]);
  assert.match(h.text(), /not confirmation of physical shutdown/);
});

test("legacy power-off retains its endpoint rather than substituting owner clean-close", async () => {
  const h = await harness({ handler: legacyHandler });
  await h.click("Power off (ready)");
  assert.deepEqual(h.posts(), [{ path: "/control/poweroff", body: {} }]);
});

const interrupted = () => ({ ...runView("suspended", { run_token_highwater: revision,
  operation_id_highwater: "9007199254740993", recovered: false }), recovery_supported: true });

test("idle recovery requires a new deliberate choice bound to exact durable high-waters", async () => {
  let recovered = false;
  const h = await harness({ handler: c => {
    if (c.path === "/control/run") return recovered ? runView("closed", { recovered: true }) : interrupted();
    if (c.path === "/control/recover") { recovered = true; return { transition_acknowledged: true }; }
  } });
  assert.equal(h.posts().length, 0);
  await h.click("Recover interrupted idle run");
  assert.equal(h.button("Confirm idle recovery").disabled, true);
  const choice = h.input("I explicitly choose recovery without enabling watering");
  assert.equal(choice.checked, false);
  choice.checked = true; choice.listeners.change();
  await h.click("Confirm idle recovery");
  assert.deepEqual(h.posts(), [{ path: "/control/recover", body: { expected_revision: revision,
    expected_run_token: revision, expected_operation_highwater: "9007199254740993" } }]);
  assert.match(h.text(), /Watering remains disabled and devices disarmed/);
  assert.equal(h.button("Recover interrupted idle run").disabled, true);
  await h.click("Explicit clean OPEN");
  assert.equal(h.button("Confirm clean transition").disabled, true);
  assert.equal(h.posts().length, 1);
});

test("lost recovery response and unavailable readback never enable or retry", async () => {
  let lost = false;
  const h = await harness({ handler: c => {
    if (c.path === "/control/run") { if (lost) throw new Error("offline readback"); return interrupted(); }
    if (c.path === "/control/recover") { lost = true; throw new Error("lost recovery response"); }
  } });
  await h.click("Recover interrupted idle run");
  const choice = h.input("I explicitly choose recovery without enabling watering");
  choice.checked = true; choice.listeners.change(); await h.click("Confirm idle recovery");
  assert.match(h.text(), /lost recovery response/); assert.match(h.text(), /offline readback/);
  assert.equal(h.button("Recover interrupted idle run").disabled, true);
  assert.equal(h.button("Explicit clean OPEN").disabled, true);
  assert.equal(h.posts().length, 1);
});

test("revoked, owned, unsupported and malformed-token runs cannot offer idle recovery", async () => {
  for (const patch of [{ recovery_supported: false }, { run: { ...interrupted().run, revoked: true } },
    { run: { ...interrupted().run, owned: true } }, { run: { ...interrupted().run, run_token_highwater: "0" } },
    { run: { ...interrupted().run, operation_id_highwater: 9007199254740992 } }]) {
    const h = await harness({ handler: c => c.path === "/control/run" ? { ...interrupted(), ...patch } : undefined });
    assert.equal(h.button("Recover interrupted idle run").disabled, true); assert.equal(h.posts().length, 0);
  }
});

test("ABORT during idle recovery confirmation cancels the local authority to submit", async () => {
  const h = await harness({ handler: c => c.path === "/control/run" ? interrupted() : undefined });
  await h.click("Recover interrupted idle run");
  const choice = h.input("I explicitly choose recovery without enabling watering");
  choice.checked = true; choice.listeners.change();
  await h.click("Global ABORT"); assert.equal(h.button("Confirm idle recovery").disabled, true);
  await h.button("Confirm idle recovery").listeners.click();
  assert.deepEqual(h.posts(), [{ path: "/operations/abort", body: {} }]);
});

test("expired run readback or disconnected snapshots disable ordinary transitions, not ABORT", async () => {
  for (const invalidate of ["expire", "disconnect"]) {
    const h = await harness();
    await h.click("Clean CLOSE"); h.choose("true");
    h[invalidate](); await h.click("Confirm clean transition");
    assert.equal(h.posts().length, 0);
    await h.click("Global ABORT");
    assert.deepEqual(h.posts(), [{ path: "/operations/abort", body: {} }]);
  }
});

test("ABORT immediately fences a pending recovery dialog before its HTTP response", async () => {
  let release;
  const h = await harness({ handler: c => c.path === "/control/run" ? interrupted() :
    c.path === "/operations/abort" ? new Promise(resolve => { release = resolve; }) : undefined });
  await h.click("Recover interrupted idle run");
  const choice = h.input("I explicitly choose recovery without enabling watering");
  choice.checked = true; choice.listeners.change();
  const request = h.button("Global ABORT").listeners.click(); await flush();
  assert.equal(h.button("Confirm idle recovery").disabled, true);
  await h.button("Confirm idle recovery").listeners.click();
  assert.deepEqual(h.posts(), [{ path: "/operations/abort", body: {} }]);
  release({}); await request;
});

test("hung run readback is aborted and a complete reconnect can read again without commands", async () => {
  let hung = true;
  const h = await harness({ handler: (c, options) => {
    if (c.path === "/control/run" && hung) return new Promise((resolve, reject) => {
      options.signal.addEventListener("abort", () => reject(new Error("read deadline exceeded")));
    });
  } });
  assert.equal(h.button("Clean CLOSE").disabled, true);
  h.expire(); await flush();
  assert.match(h.text(), /read deadline exceeded/);
  assert.equal(h.button("Clean CLOSE").disabled, true);
  hung = false; await h.reconnect();
  assert.equal(h.button("Clean CLOSE").disabled, false);
  assert.equal(h.posts().length, 0);
});

test("pre-ABORT readback cannot restore enable eligibility after its late response", async () => {
  let release;
  const h = await harness({ handler: c => c.path === "/control/run" ? new Promise(resolve => { release = resolve; }) : undefined });
  await h.click("Global ABORT");
  release(runView("closed")); await flush();
  assert.equal(h.button("Explicit clean OPEN").disabled, true);
  assert.deepEqual(h.posts(), [{ path: "/operations/abort", body: {} }]);
});

test("leaving Control cancels its subscription and discards late readback", async () => {
  let release;
  const h = await harness({ handler: c => c.path === "/control/run" ? new Promise(resolve => { release = resolve; }) : undefined });
  h.context.leaveControl();
  const count = h.calls.length;
  await h.reconnect(); assert.equal(h.calls.length, count);
  release(runView("closed")); await flush();
  assert.equal(h.button("Explicit clean OPEN").disabled, true);
  assert.equal(h.posts().length, 0);
});

test("CLOSE dialog requires labeled explicit choice and cancel has no side effects", async () => {
  const h = await harness();
  await h.click("Clean CLOSE");
  assert.ok(h.input("Clean CLOSE").open);
  assert.equal(h.button("Confirm clean transition").disabled, true);
  assert.equal(h.input("Desired enable on restart").value, "");
  assert.equal(h.button("Global ABORT").disabled, false);
  await h.click("Cancel clean transition");
  assert.equal(h.all().some(n => n.tag === "dialog"), false);
  assert.equal(h.posts().length, 0);
});

test("busy CLOSE exposes refusal, exact revision, and never implicitly cancels work", async () => {
  const h = await harness({ handler: c => c.path === "/control/clean-close" ? { httpStatus: 409, reason: "busy" } : undefined });
  await h.click("Clean CLOSE"); h.choose("false"); await h.click("Confirm clean transition");
  assert.deepEqual(h.posts(), [{ path: "/control/clean-close", body: { expected_revision: revision, desired_enable_on_restart: false } }]);
  assert.match(h.text(), /busy/);
  assert.equal(h.calls.at(-1).path, "/control/run");
});

test("desired-disabled CLOSE never auto-enables; OPEN needs a new explicit checkbox choice", async () => {
  let phase = "open";
  const h = await harness({ handler: c => {
    if (c.path === "/control/run") return runView(phase);
    if (c.path === "/control/clean-close") { phase = "closed"; return { transition_acknowledged: true }; }
    if (c.path === "/control/clean-open") { phase = "open"; return { transition_acknowledged: true }; }
  } });
  await h.click("Clean CLOSE"); h.choose("false"); await h.click("Confirm clean transition");
  assert.equal(h.posts().length, 1);
  assert.match(h.text(), /not hydraulic completion/);
  await h.click("Explicit clean OPEN");
  assert.equal(h.button("Confirm clean transition").disabled, true);
  h.choose(false); assert.equal(h.button("Confirm clean transition").disabled, true);
  h.choose(true); await h.click("Confirm clean transition");
  assert.deepEqual(h.posts()[1], { path: "/control/clean-open", body: { expected_revision: revision, explicit_enable: true } });
});

test("stale revision reason remains visible after fresh readback without retry", async () => {
  const h = await harness({ handler: c => c.path === "/control/clean-close" ? { httpStatus: 409, reason: "stale_revision" } : undefined });
  await h.click("Clean CLOSE"); h.choose("true"); await h.click("Confirm clean transition");
  assert.match(h.text(), /stale_revision/); assert.equal(h.posts().length, 1);
  assert.equal(h.posts()[0].body.expected_revision, revision);
});

test("lost response reads state; unavailable readback preserves uncertainty and disables new transitions", async () => {
  let lost = false;
  const h = await harness({ handler: c => {
    if (c.path === "/control/clean-close") { lost = true; throw new Error("lost response"); }
    if (lost && c.path === "/control/run") throw new Error("readback offline");
  } });
  await h.click("Clean CLOSE"); h.choose("false"); await h.click("Confirm clean transition");
  assert.match(h.text(), /lost response/); assert.match(h.text(), /readback offline/);
  assert.equal(h.button("Clean CLOSE").disabled, true); assert.equal(h.button("Explicit clean OPEN").disabled, true);
  assert.equal(h.posts().length, 1);
  lost = false; await h.click("Read clean-run state");
  assert.equal(h.button("Clean CLOSE").disabled, false);
  assert.equal(h.posts().length, 1);
});

test("lost OPEN response and reload never automatically retry or enable", async () => {
  let phase = "closed";
  const handler = c => {
    if (c.path === "/control/run") return runView(phase);
    if (c.path === "/control/clean-open") { phase = "open"; throw new Error("lost open ACK"); }
  };
  const h = await harness({ handler });
  await h.click("Explicit clean OPEN"); h.choose(true); await h.click("Confirm clean transition");
  assert.equal(h.posts().length, 1); assert.match(h.text(), /lost open ACK/);
  assert.equal(h.button("Explicit clean OPEN").disabled, true);
  const reload = await harness({ handler }); assert.equal(reload.posts().length, 0);
});

for (const phase of ["bootstrap", "closed", "suspended", "revoked"]) {
  test(phase + " phase is rendered truthfully and only eligible phases offer OPEN", async () => {
    const h = await harness({ handler: c => c.path === "/control/run" ? runView(phase) : undefined });
    assert.match(h.text(), new RegExp(phase));
    assert.equal(h.button("Explicit clean OPEN").disabled, !["bootstrap", "closed"].includes(phase));
    assert.equal(h.button("Clean CLOSE").disabled, true);
    assert.equal(h.posts().length, 0);
  });
}

test("missing run facts and malformed owner detection do not fall back to legacy controls", async () => {
  for (const handler of [c => c.path === "/control/run" ? { state_unavailable: true, run: null } : undefined,
    c => c.path === "/config/owner" ? {} : undefined]) {
    const h = await harness({ handler });
    assert.equal(h.button("Clean CLOSE").disabled, true);
    assert.equal(h.button("Explicit clean OPEN").disabled, true);
    await h.click("Global ABORT");
    assert.deepEqual(h.posts(), [{ path: "/operations/abort", body: {} }]);
    assert.equal(h.calls.some(c => c.path === "/control"), false);
  }
});

test("ABORT remains accessible during the deliberate dialog and blocks stale confirmation", async () => {
  const h = await harness(); await h.click("Clean CLOSE"); h.choose("true");
  await h.click("Global ABORT");
  assert.equal(h.button("Confirm clean transition").disabled, true);
  await h.button("Confirm clean transition").listeners.click();
  assert.deepEqual(h.posts(), [{ path: "/operations/abort", body: {} }]);
  await h.click("Cancel clean transition");
  assert.equal(h.button("Clean CLOSE").disabled, true);
});

const manualZone = { id: "9", pc_serial: 1, vc_serial: 2, outlet: 0, plant_count: 3,
  enabled: 1, manual_dose_ul: "9007199254740993", manual_basis: 1,
  manual_max_runtime_us: "60000000", volume_limit_ul: "99999999999999999" };
const zonePage = zones => ({ available: true, revision, offset: 0, total: zones.length, zones, next_offset: null });

test("disabled IRG reasons are uniquely associated and focusable across locales and rerenders", async () => {
  const cases = [
    [{ ...manualZone, outlet_mask: 0 }, "control_irg_reason_projection_malformed"],
    [{ ...manualZone, manual_dose_ul: 10 }, "control_irg_reason_projection_malformed"],
    [{ ...manualZone, plant_count: 0 }, "control_irg_reason_no_flowers"],
    [{ ...manualZone, manual_dose_ul: "0" }, "control_irg_reason_no_dose"],
    [{ ...manualZone, manual_max_runtime_us: "0" }, "control_irg_reason_no_runtime"],
    [{ ...manualZone, volume_limit_ul: "0" }, "control_irg_reason_no_volume"],
    [{ ...manualZone, enabled: 0 }, "control_irg_reason_disabled"],
    [{ id: "9", pc_serial: 1, vc_serial: 2, outlet: 0, plant_count: 3 }, "control_irg_reason_projection_unsupported"],
    [{ ...manualZone, outlet_mask: 3 }, "control_irg_reason_grouped"],
  ];
  const zones = cases.map(([zone], index) => ({ ...zone, id: String(index + 1), pc_serial: index + 1 }));
  const h = await harness({ handler: c => {
    if (!c.path.startsWith("/config/owner/zones?")) return undefined;
    const offset = Number(new URLSearchParams(c.path.split("?")[1]).get("offset"));
    const page = zones.slice(offset, offset + 4);
    return { available: true, revision, offset, total: zones.length, zones: page,
      next_offset: offset + page.length === zones.length ? null : offset + page.length };
  } });
  for (const locale of ["en", "ru", "en"]) {
    vm.runInContext(`setLocale(${JSON.stringify(locale)})`, h.context);
    await vm.runInContext("loadControl()", h.context); await flush();
    const buttons = h.all().filter(n => n.tag === "button" && n["aria-describedby"]?.startsWith("control-irg-reason-"));
    assert.equal(buttons.length, cases.length);
    assert.equal(new Set(buttons.map(b => b["aria-describedby"])).size, cases.length);
    buttons.forEach((button, index) => {
      assert.equal(button.disabled, true);
      assert.equal(button.listeners.click, undefined);
      const reason = h.all().filter(n => n.id === button["aria-describedby"]);
      assert.equal(reason.length, 1);
      assert.equal(reason[0].getAttribute("tabindex"), "0");
      assert.ok(reason[0].textContent.includes(vm.runInContext(`t(${JSON.stringify(cases[index][1])})`, h.context)));
      assert.equal(reason[0].id, "control-irg-reason-" + index);
    });
    assert.equal(h.posts().length, 0);
  }
  await h.click("Global ABORT");
  assert.deepEqual(h.posts(), [{ path: "/operations/abort", body: {} }]);
});

test("eligible IRG without a valid revision describes its read-only control", async () => {
  const h = await harness();
  h.context.target = new Element("div", h.root.document);
  vm.runInContext("renderOwnerIrg(target, [" + JSON.stringify(manualZone) + "], irgProjection([" + JSON.stringify(manualZone) + "]), null, 'test-reason')", h.context);
  const reason = h.context.target.children.find(n => n.id === "test-reason");
  const button = h.context.target.children.find(n => n.tag === "button");
  assert.equal(button["aria-describedby"], reason.id);
  assert.equal(reason.getAttribute("tabindex"), "0");
  assert.match(reason.textContent, /Read-only/);
  assert.equal(h.posts().length, 0);
});

test("web STOP exists only in the shell and remains available during a control dialog", async () => {
  const h = await harness();
  assert.equal(h.all().filter(n => n.tag === "button" && n.textContent === "ABORT ALL").length, 1);
  const routeNodes = []; const visit = n => { routeNodes.push(n); n.children.forEach(visit); }; visit(h.root);
  assert.equal(routeNodes.some(n => n.tag === "button" && /^(ABORT ALL|Global ABORT|Stop)$/.test(n.textContent)), false);
  await h.click("Clean CLOSE");
  assert.equal(h.context.document.activeElement.textContent, "Cancel clean transition");
  await h.click("Global ABORT");
  assert.deepEqual(h.posts(), [{ path: "/operations/abort", body: {} }]);
});

test("manual IRG confirms exact wide policy and retries a lost START with the same key", async () => {
  let attempts = 0;
  const h = await harness({ handler: c => {
    if (c.path.startsWith("/config/owner/zones?")) return zonePage([manualZone]);
    if (c.path === "/operations/start") {
      if (++attempts === 1) throw new Error("lost response");
      return { id: "12", zone_id: c.body.zone_id, client_key: c.body.idempotency_key,
        authority: "a".repeat(32), effective_revision: c.body.expected_revision, phase: 10, outcome: 1 };
    }
  } });
  await h.click("START reviewed manual IRG");
  assert.match(h.text(), /27021597764222979 uL/);
  assert.equal(h.posts().length, 0);
  await h.click("Confirm manual START");
  assert.equal(h.posts().length, 1);
  const body = h.posts()[0].body;
  assert.equal(body.zone_id, "9"); assert.equal(body.expected_revision, revision);
  assert.match(body.idempotency_key, /^[a-f0-9]{32}$/);
  await h.click("Retry SAME key");
  assert.deepEqual(h.posts()[1], h.posts()[0]);
  assert.equal(h.button("Retry SAME key"), undefined);
});

test("manual IRG reload retains ambiguous intent and refuses retry against a replaced authority", async () => {
  const storage = new Map();
  const first = await harness({ storage, handler: c => {
    if (c.path.startsWith("/config/owner/zones?")) return zonePage([manualZone]);
    if (c.path === "/operations/start") throw new Error("lost response");
  } });
  await first.click("START reviewed manual IRG");
  await first.click("Confirm manual START");
  const before = [...storage.values()][0];
  first.context.leaveControl();
  const reload = await harness({ storage, handler: c => {
    if (c.path.startsWith("/config/owner/zones?")) return zonePage([manualZone]);
    if (c.path === "/operations/authority") return { identity: "b".repeat(32) };
  } });
  assert.equal(reload.button("START reviewed manual IRG"), undefined);
  await reload.click("Retry SAME key");
  assert.equal(reload.posts().length, 0);
  assert.equal([...storage.values()][0], before);
});

test("stale retry authority reply cannot revive a terminal intent or issue START", async () => {
  const key = "watering.owner.intent.v1", body = { zone_id: "9", expected_revision: revision, idempotency_key: "1".repeat(32) };
  const intent = { authority: "a".repeat(32), transport_version: 1, ambiguous: true, in_flight: false, body };
  const storage = new Map([[key, JSON.stringify(intent)]]);
  let release;
  const h = await harness({ storage, handler: c => {
    if (c.path.startsWith("/config/owner/zones?")) return zonePage([manualZone]);
    if (c.path === "/operations/authority") return new Promise(resolve => { release = resolve; });
  } });
  const retry = h.button("Retry SAME key").listeners.click(); await flush();
  const terminal = JSON.stringify({ ...intent, id: "12", terminal: true, ambiguous: false });
  storage.set(key, terminal); h.storageChanged(key);
  release({ identity: "a".repeat(32) }); await retry; await flush();
  assert.equal(h.button("Retry SAME key"), undefined);
  assert.equal(storage.get(key), terminal);
  assert.equal(h.posts().length, 0);
});

test("START whole-response timeout retains ambiguous intent without automatic replay", async () => {
  let release, postedBody;
  const h = await harness({ handler: c => {
    if (c.path.startsWith("/config/owner/zones?")) return zonePage([manualZone]);
    if (c.path === "/operations/start") { postedBody = c.body; return { responseBody: new Promise(resolve => { release = resolve; }) }; }
  } });
  await h.click("START reviewed manual IRG");
  const pending = h.button("Confirm manual START").listeners.click(); await flush();
  assert.equal(h.posts().length, 1);
  await h.runTimers(); await pending;
  const intent = JSON.parse([...h.storage.values()][0]);
  assert.equal(intent.ambiguous, true); assert.equal(intent.in_flight, false);
  assert.ok(h.button("Retry SAME key"));
  const saved = [...h.storage.values()][0];
  release({ id: "12", zone_id: postedBody.zone_id, client_key: postedBody.idempotency_key,
    authority: "a".repeat(32), effective_revision: revision, phase: 10, outcome: 1 });
  await flush();
  assert.equal([...h.storage.values()][0], saved);
  assert.ok(h.button("Retry SAME key"));
  await h.runTimers(); assert.equal(h.posts().length, 1);
});

test("queued cancellation body timeout stays ambiguous and late success cannot replace terminal observation", async () => {
  let body, releaseCancel, releasePoll;
  const operation = phase => ({ id: "12", zone_id: "9", client_key: body.idempotency_key,
    authority: "a".repeat(32), effective_revision: revision, phase, outcome: phase === 10 ? 2 : 0 });
  const h = await harness({ handler: c => {
    if (c.path.startsWith("/config/owner/zones?")) return zonePage([manualZone]);
    if (c.path === "/operations/start") { body = c.body; return operation(2); }
    if (c.path === "/operations/cancel-queued") return { responseBody: new Promise(resolve => { releaseCancel = resolve; }) };
    if (c.path === "/operations?id=12") return new Promise(resolve => { releasePoll = resolve; });
  } });
  await h.click("START reviewed manual IRG"); await h.click("Confirm manual START");
  const pending = h.button("Cancel queued operation").listeners.click(); await flush();
  await h.runTimers(); await pending;
  assert.match(h.text(), /Queued cancellation outcome unknown/);
  assert.equal(h.button("Cancel queued operation"), undefined);
  assert.deepEqual(h.posts().map(c => c.path), ["/operations/start", "/operations/cancel-queued"]);
  releasePoll(operation(10)); await flush();
  assert.match(h.text(), /Terminal/);
  const observed = h.text(), saved = [...h.storage.values()][0];
  releaseCancel({ authority: "a".repeat(32), id: "12", queued_cancellation: "committed" });
  await flush();
  assert.equal(h.text(), observed);
  assert.equal([...h.storage.values()][0], saved);
  assert.equal(h.posts().length, 2);
});

test("timely queued cancellation acknowledgement survives a same-operation poll", async () => {
  let body, releaseCancel, releasePoll;
  const operation = () => ({ id: "12", zone_id: "9", client_key: body.idempotency_key,
    authority: "a".repeat(32), effective_revision: revision, phase: 2, outcome: 0 });
  const h = await harness({ handler: c => {
    if (c.path.startsWith("/config/owner/zones?")) return zonePage([manualZone]);
    if (c.path === "/operations/start") { body = c.body; return operation(); }
    if (c.path === "/operations?id=12") return new Promise(resolve => { releasePoll = resolve; });
    if (c.path === "/operations/cancel-queued") return { responseBody: new Promise(resolve => { releaseCancel = resolve; }) };
  } });
  await h.click("START reviewed manual IRG"); await h.click("Confirm manual START");
  await h.runTimers();
  const pending = h.button("Cancel queued operation").listeners.click(); await flush();
  releasePoll(operation()); await flush();
  releaseCancel({ authority: "a".repeat(32), id: "12", queued_cancellation: "committed" });
  await pending; await flush();
  assert.match(h.text(), /Queued cancellation committed/);
  assert.doesNotMatch(h.text(), /Queued cancellation requested/);
  assert.equal(h.button("Cancel queued operation"), undefined);
  assert.deepEqual(h.posts().map(c => c.path), ["/operations/start", "/operations/cancel-queued"]);
});

test("old cancellation failure cannot alter a replacement intent with the same operation ID", async () => {
  let body, rejectCancel;
  const h = await harness({ handler: c => {
    if (c.path.startsWith("/config/owner/zones?")) return zonePage([manualZone]);
    if (c.path === "/operations/start") {
      body = c.body;
      return { id: "12", zone_id: "9", client_key: body.idempotency_key,
        authority: "a".repeat(32), effective_revision: revision, phase: 2, outcome: 0 };
    }
    if (c.path === "/operations/cancel-queued") return new Promise((resolve, reject) => { rejectCancel = reject; });
  } });
  await h.click("START reviewed manual IRG"); await h.click("Confirm manual START");
  const pending = h.button("Cancel queued operation").listeners.click(); await flush();
  const key = "watering.owner.intent.v1", replacement = { authority: "b".repeat(32), transport_version: 1,
    ambiguous: false, in_flight: false, id: "12", terminal: false,
    body: { ...body, idempotency_key: "2".repeat(32) } };
  h.storage.set(key, JSON.stringify(replacement)); h.storageChanged(key);
  const before = h.text();
  rejectCancel(new Error("old cancellation failed")); await pending; await flush();
  assert.equal(h.text(), before);
  assert.doesNotMatch(h.text(), /old cancellation failed|Queued cancellation outcome unknown/);
  assert.equal(h.storage.get(key), JSON.stringify(replacement));
  assert.deepEqual(h.posts().map(c => c.path), ["/operations/start", "/operations/cancel-queued"]);
});

test("authority and retirement whole-response timeouts do not dispatch or discard", async () => {
  let stall = true;
  const h = await harness({ handler: c => {
    if (c.path.startsWith("/config/owner/zones?")) return zonePage([manualZone]);
    if (c.path === "/operations/authority" && stall) return { responseBody: new Promise(() => {}) };
    if (c.path === "/operations/start") return { httpStatus: 409, error: "queue_full", ready: true, durable: true };
  } });
  await h.click("START reviewed manual IRG");
  const first = h.button("Confirm manual START").listeners.click(); await flush();
  await h.runTimers(); await first;
  assert.equal(h.posts().length, 0); assert.equal(h.storage.size, 0);
  assert.match(h.text(), /timeout/);
  stall = false;
  await h.click("START reviewed manual IRG"); await h.click("Confirm manual START");
  assert.equal(h.storage.size, 1);
  stall = true;
  const retire = h.button("New request after terminal result or rejection").listeners.click(); await flush();
  await h.runTimers(); await retire;
  assert.equal(h.storage.size, 1); assert.equal(h.posts().length, 1);
  assert.match(h.text(), /timeout/);
});

test("manual IRG observation retries transient errors and resumes after visibility changes", async () => {
  let body, reads = 0;
  const operation = phase => ({ id: "12", zone_id: body.zone_id, client_key: body.idempotency_key,
    authority: "a".repeat(32), effective_revision: body.expected_revision, phase, outcome: phase === 10 ? 1 : 0 });
  const h = await harness({ handler: c => {
    if (c.path.startsWith("/config/owner/zones?")) return zonePage([manualZone]);
    if (c.path === "/operations/start") { body = c.body; return operation(2); }
    if (c.path === "/operations?id=12") { if (++reads === 1) throw new Error("temporary"); return operation(10); }
  } });
  await h.click("START reviewed manual IRG"); await h.click("Confirm manual START");
  assert.ok(h.button("Cancel queued operation"));
  await h.runTimers();
  assert.equal(reads, 1);
  assert.equal(h.button("Cancel queued operation"), undefined);
  assert.match(h.text(), /polling will retry/);
  await h.visibility(true);
  await h.runTimers();
  assert.equal(reads, 1);
  await h.visibility(false);
  await h.runTimers();
  assert.equal(reads, 2);
  assert.match(h.text(), /Terminal/);
  assert.equal(h.posts().length, 1);
});

test("manual intent synchronizes target cards and never exposes another zone cancellation", async () => {
  const second = { ...manualZone, id: "10", outlet: 1 };
  let body;
  const h = await harness({ handler: c => {
    if (c.path.startsWith("/config/owner/zones?")) return zonePage([manualZone, second]);
    if (c.path === "/operations/start") {
      body = c.body;
      return { id: "12", zone_id: body.zone_id, client_key: body.idempotency_key,
        authority: "a".repeat(32), effective_revision: revision, phase: 2, outcome: 0 };
    }
  } });
  assert.equal(h.all().filter(n => n.textContent === "START reviewed manual IRG").length, 2);
  await h.click("START reviewed manual IRG"); await h.click("Confirm manual START");
  assert.equal(h.all().filter(n => n.textContent === "START reviewed manual IRG").length, 0);
  assert.equal(h.all().filter(n => n.textContent === "Cancel queued operation").length, 1);
  h.context.leaveControl();
  const reload = await harness({ storage: h.storage, handler: c => c.path.startsWith("/config/owner/zones?") ? zonePage([manualZone, second]) : undefined });
  assert.equal(reload.button("Cancel queued operation"), undefined);
  assert.equal(reload.calls.filter(c => c.path === "/operations?id=12").length, 0);
});

test("another card's retained intent invalidates an already open start confirmation", async () => {
  const second = { ...manualZone, id: "10", outlet: 1 };
  const h = await harness({ handler: c => {
    if (c.path.startsWith("/config/owner/zones?")) return zonePage([manualZone, second]);
    if (c.path === "/operations/start") throw new Error("lost");
  } });
  const starts = h.all().filter(n => n.textContent === "START reviewed manual IRG");
  starts[0].listeners.click(); starts[1].listeners.click();
  const confirms = h.all().filter(n => n.textContent === "Confirm manual START");
  await confirms[0].listeners.click(); await flush();
  await confirms[1].listeners.click(); await flush();
  assert.equal(h.posts().length, 1);
  assert.equal(h.posts()[0].body.zone_id, "9");
});

test("terminal intent cannot regress and requires qualified readback and authority to retire", async () => {
  const body = { zone_id: "9", expected_revision: revision, idempotency_key: "1".repeat(32) };
  const key = "watering.owner.intent.v1";
  const saved = JSON.stringify({ authority: "a".repeat(32), transport_version: 1, ambiguous: false,
    in_flight: false, id: "12", terminal: true, body });
  const storage = new Map([[key, saved]]);
  let terminal = false, authority = "b".repeat(32);
  const h = await harness({ storage, handler: c => {
    if (c.path.startsWith("/config/owner/zones?")) return zonePage([manualZone]);
    if (c.path === "/operations/authority") return { identity: authority };
    if (c.path === "/operations?id=12") return { id: "12", zone_id: "9", client_key: body.idempotency_key,
      authority: "a".repeat(32), effective_revision: revision, phase: terminal ? 10 : 2, outcome: 1 };
  } });
  assert.doesNotMatch(h.text(), /Phase: Queued/);
  await h.runTimers();
  assert.equal(storage.get(key), saved);
  assert.equal(h.button("Cancel queued operation"), undefined);
  assert.equal(h.button("New request after terminal result or rejection"), undefined);
  terminal = true; await h.runTimers();
  await h.click("New request after terminal result or rejection");
  assert.ok(storage.has(key));
  authority = "a".repeat(32);
  await h.click("New request after terminal result or rejection");
  assert.equal(storage.has(key), false);
  assert.ok(h.button("START reviewed manual IRG"));
});

test("definitive rejection can retire only after authority verification", async () => {
  let authority = "a".repeat(32);
  const h = await harness({ handler: c => {
    if (c.path.startsWith("/config/owner/zones?")) return zonePage([manualZone]);
    if (c.path === "/operations/authority") return { identity: authority };
    if (c.path === "/operations/start") return { httpStatus: 409, error: "queue_full", ready: true, durable: true };
  } });
  await h.click("START reviewed manual IRG"); await h.click("Confirm manual START");
  authority = "b".repeat(32);
  await h.click("New request after terminal result or rejection");
  assert.equal(h.storage.size, 1);
  authority = "a".repeat(32);
  await h.click("New request after terminal result or rejection");
  assert.equal(h.storage.size, 0);
});

test("poll redraw preserves cancellation focus and stalled observation times out", async () => {
  let body, calls = 0;
  const h = await harness({ handler: c => {
    if (c.path.startsWith("/config/owner/zones?")) return zonePage([manualZone]);
    if (c.path === "/operations/start") { body = c.body; return { id: "12", zone_id: "9", client_key: body.idempotency_key,
      authority: "a".repeat(32), effective_revision: revision, phase: 2, outcome: 0 }; }
    if (c.path === "/operations?id=12") {
      if (++calls === 2) return new Promise(() => {});
      return { id: "12", zone_id: "9", client_key: body.idempotency_key, authority: "a".repeat(32),
        effective_revision: revision, phase: 2, outcome: 0 };
    }
  } });
  await h.click("START reviewed manual IRG"); await h.click("Confirm manual START");
  h.button("Cancel queued operation").focus();
  await h.runTimers();
  assert.equal(h.context.document.activeElement, h.button("Cancel queued operation"));
  await h.runTimers(); await h.runTimers();
  assert.equal(h.button("Cancel queued operation"), undefined);
  assert.match(h.text(), /polling will retry.*timeout/);
  assert.equal(h.context.document.activeElement.getAttribute("role"), "status");
});

test("first authority preflight failure retains status and keyboard focus", async () => {
  const h = await harness({ handler: c => {
    if (c.path.startsWith("/config/owner/zones?")) return zonePage([manualZone]);
    if (c.path === "/operations/authority") throw new Error("authority offline");
  } });
  await h.click("START reviewed manual IRG"); await h.click("Confirm manual START");
  assert.match(h.text(), /authority offline/);
  assert.equal(h.context.document.activeElement.getAttribute("role"), "status");
  assert.equal(h.posts().length, 0);
});

test("manual IRG rejects malformed policy and grouped lines without dispatch", async () => {
  for (const zones of [[{ ...manualZone, manual_dose_ul: 10 }],
    [manualZone, { ...manualZone, id: "10" }], [{ ...manualZone, outlet_mask: 3 }]]) {
    const h = await harness({ handler: c => c.path.startsWith("/config/owner/zones?") ? zonePage(zones) : undefined });
    assert.equal(h.button("START reviewed manual IRG"), undefined);
    assert.equal(h.posts().length, 0);
  }
});

test("removed or ineligible retained target keeps a Watering recovery link", async () => {
  const key = "watering.owner.intent.v1", body = { zone_id: "9", expected_revision: revision, idempotency_key: "1".repeat(32) };
  for (const zones of [[], [{ ...manualZone, enabled: 0 }]]) {
    const storage = new Map([[key, JSON.stringify({ authority: "a".repeat(32), transport_version: 1,
      ambiguous: true, in_flight: false, body })]]);
    const h = await harness({ storage, handler: c => c.path.startsWith("/config/owner/zones?") ? zonePage(zones) : undefined });
    assert.ok(h.all().some(n => n.tag === "a" && n.href === "#watering" && /retained START recovery/.test(n.textContent)));
    assert.equal(h.button("START reviewed manual IRG"), undefined);
    assert.equal(h.posts().length, 0);
  }
});

test("owner maintenance hides wet actions and preserves exact wide integer ledger facts", async () => {
  const h = await harness({ section: "maintenance" });
  assert.equal(h.root.children.some(n => n.tag === "button" || n.tag === "input"), false);
  assert.match(h.text(), /Fill, prime, blowout and load jobs are unsupported/);
  for (const value of ["18446744073709551615", "9007199254740993", "18446744073709551614", "9007199254740995"]) assert.match(h.text(), new RegExp(value));
  assert.equal(h.posts().length, 0);
});

test("missing owner ledger facts cannot display fake LEVEL, inventory or legacy fallback", async () => {
  const h = await harness({ section: "maintenance", handler: c => c.path === "/maintenance" ? {
    ...ledger({ tank_known: false, inventory_ul: "123456", spendable_ul: 9007199254740992, uncertain: true }), available_ul: 999999,
  } : undefined });
  assert.doesNotMatch(h.text(), /123456|999999|9007199254740992/);
  assert.match(h.text(), /unavailable/); assert.match(h.text(), /true/);
  const missing = await harness({ section: "maintenance", handler: c => c.path === "/maintenance" ? { capacity_ul: 100000 } : undefined });
  assert.match(missing.text(), /legacy maintenance values are not substituted/);
  assert.equal(missing.all().filter(n => n.tag === "button").length, 1);
});

test("maintenance request errors stay visible instead of rendering wet controls", async () => {
  const h = await harness({ section: "maintenance", handler: c => c.path === "/maintenance" ? { httpStatus: 503, error: "ledger_unavailable" } : undefined });
  assert.match(h.text(), /ledger_unavailable/);
  assert.equal(h.all().filter(n => n.tag === "button").length, 1);
});

test("unattached legacy maintenance retains its existing actions", async () => {
  const h = await harness({ section: "maintenance", handler: c => c.path === "/config/owner" ? { available: false, durable: false } :
    c.path === "/maintenance" ? { capacity_ul: 1000000 } : undefined });
  assert.ok(h.button("Fill")); assert.ok(h.button("Blow-out")); assert.ok(h.button("Load"));
});

test("an older maintenance response cannot replace a newer ledger observation", async () => {
  let reads = 0, release;
  const h = await harness({ section: "maintenance", handler: c => {
    if (c.path !== "/maintenance") return undefined;
    if (++reads === 2) return new Promise(resolve => { release = resolve; });
    return ledger({ inventory_ul: "333" });
  } });
  const old = vm.runInContext("loadMaintenance()", h.context);
  await flush();
  await vm.runInContext("loadMaintenance()", h.context);
  release(ledger({ inventory_ul: "222" }));
  await old;
  assert.match(h.text(), /333/);
  assert.doesNotMatch(h.text(), /222/);
});
