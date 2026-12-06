const { test } = require("node:test");
const assert = require("node:assert/strict");
const vm = require("node:vm");
const fs = require("node:fs");
const path = require("node:path");

// Labels and deliberate dialog choices are exercised, not bypassed by direct handler calls.
class Element {
  constructor(tag) { this.tag = tag; this.children = []; this.listeners = {}; this.value = ""; this.textContent = ""; }
  appendChild(child) { child.parent = this; this.children.push(child); return child; }
  setAttribute(name, value) { this[name] = value; }
  addEventListener(name, fn) { this.listeners[name] = fn; }
  set innerHTML(value) { this.children = []; }
  get innerHTML() { return ""; }
  remove() { this.parent.children = this.parent.children.filter(child => child !== this); }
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
async function harness({ handler, section = "control", liveBase } = {}) {
  const root = new Element("div"), calls = [];
  let now = 0, fresh = true, listener;
  const timers = new Map(); let timerId = 0;
  const context = vm.createContext({ console, AbortController,
    document: { createElement: tag => new Element(tag), getElementById: () => root },
    setState: () => {}, state: {},
    snapshotFresh: () => fresh, performance: { now: () => now },
    subscribe: fn => { listener = fn; return () => { listener = null; }; },
    setTimeout: fn => { timers.set(++timerId, fn); return timerId; }, clearTimeout: id => timers.delete(id),
    fetch: async (url, options = {}) => {
      const call = { path: url.replace("/api/v1", ""), body: options.body && JSON.parse(options.body) };
      calls.push(call);
      if (liveBase) return fetch(liveBase + url, { ...options, signal: AbortSignal.timeout(5000) });
      const result = handler && await handler(call, options);
      const body = result === undefined ? (call.path === "/config/owner" ? { attached: true, available: true, durable: true, revision } :
        call.path === "/control/run" ? runView() : call.path === "/maintenance" ? ledger() :
          { transition_acknowledged: true, reason: "ok" }) : result;
      return { ok: !body.httpStatus, status: body.httpStatus || 200, json: async () => body };
    },
  });
  for (const file of ["i18n.js", "api.js", "sections/control.js", "sections/maintenance.js"]) {
    vm.runInContext(fs.readFileSync(path.join(__dirname, "..", "js", file), "utf8"), context, { filename: file });
  }
  await vm.runInContext(section === "control" ? "loadControl()" : "loadMaintenance()", context);
  await flush();
  const all = () => {
    const nodes = [];
    const visit = n => { nodes.push(n); n.children.forEach(visit); };
    visit(root); return nodes;
  };
  const button = name => all().find(n => n.tag === "button" && n.textContent === name);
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
  return { root, calls, context, all, button, input, click, choose,
    disconnect: () => { fresh = false; if (listener) listener(); },
    reconnect: async () => { fresh = true; context.state.snapshot = {}; if (listener) listener(); await flush(); },
    expire: () => { now += 6000; for (const fn of [...timers.values()]) fn(); timers.clear(); },
    text: () => all().map(n => n.textContent).join("\n"), posts: () => calls.filter(c => c.body !== undefined) };
}

test("owner load makes no AUTO, raw output, legacy status or enable request", async () => {
  const h = await harness();
  assert.deepEqual(h.calls.map(c => c.path), ["/config/owner", "/config/owner", "/control/run"]);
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
  await h.click("Global ABORT"); await h.click("Confirm idle recovery");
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
  await h.click("Confirm idle recovery");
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
  assert.equal(h.button("Global ABORT").disabled, undefined);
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
  await h.click("Confirm clean transition");
  assert.deepEqual(h.posts(), [{ path: "/operations/abort", body: {} }]);
  await h.click("Cancel clean transition");
  assert.equal(h.button("Clean CLOSE").disabled, true);
});

test("owner maintenance hides wet actions and preserves exact wide integer ledger facts", async () => {
  const h = await harness({ section: "maintenance" });
  assert.equal(h.all().some(n => n.tag === "button" || n.tag === "input"), false);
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
  assert.equal(missing.all().some(n => n.tag === "button"), false);
});

test("maintenance request errors stay visible instead of rendering wet controls", async () => {
  const h = await harness({ section: "maintenance", handler: c => c.path === "/maintenance" ? { httpStatus: 503, error: "ledger_unavailable" } : undefined });
  assert.match(h.text(), /ledger_unavailable/);
  assert.equal(h.all().some(n => n.tag === "button"), false);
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
