const { test } = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");

const authority = "1234567890abcdef1234567890abcdef";
const entry = (patch = {}) => ({ id: "9007199254740993", zone_id: "9007199254740995", pc_serial: 2147483649,
  vc_serial: 1, outlet: 0, trigger: 2, requested_ul: "18446744073709551614", effective_revision: "4294967295",
  position: 1, phase: 0, deadline_us: "9007199259740993", not_before_us: null, window_close_us: null,
  civil_open_epoch_s: null, civil_close_epoch_s: null, deadline_reached: false,
  remaining_at_observation_us: "5000000", ...patch });
const queue = (patch = {}) => ({ source: "owner", read_only: true, permission: false, authority,
  run_token: "9007199254740994", boot_id: 7, observed_at_us: "9007199254740993", effective_revision: "4294967295",
  clock_generation: "18446744073709551614", time_basis: "live_owner_run_monotonic_us_not_utc",
  civil_time_basis: "original_local_calendar_epoch_s_not_utc", observed_fixed_offset_min: -180,
  clock_valid: false, monotonic_valid: true, waiting_capacity: 4, durable_live_capacity: 4,
  waiting_count: 1, durable_live_count: 1, store_ready: true, store_fenced: false, run_owned: true,
  run_frozen: false, run_revoked: false, control_suspended: false, recovery_required: false,
  recovery_commands_pending: false, active: null, waiting: [entry()], ...patch });
const keys = ["title", "notice", "unavailable", "fresh", "active", "waiting", "none", "refresh", "cancel", "confirm", "ack", "dismiss",
  "consequences", "pending", "cancelled", "not_queued", "owner_changed", "ambiguous"].map(key => "owner_queue_" + key);

const deferred = () => { let resolve, reject; const promise = new Promise((a, b) => { resolve = a; reject = b; }); return { promise, resolve, reject }; };
class Element {
  constructor(tag) { this.tag = tag; this.children = []; this.listeners = {}; this.ownText = ""; this.checked = false; this.style = {}; }
  appendChild(child) { child.parentNode = this; this.children.push(child); return child; }
  remove() { const parent = this.parentNode; if (parent) parent.children = parent.children.filter(child => child !== this); this.parentNode = null; }
  setAttribute(key, value) { this[key] = value; }
  addEventListener(key, fn) { this.listeners[key] = fn; }
  removeEventListener(key, fn) { if (this.listeners[key] === fn) delete this.listeners[key]; }
  focus() { if (!this.disabled) this.ownerDocument.activeElement = this; }
  set textContent(value) { this.ownText = value; this.children = []; }
  get textContent() { return this.ownText + this.children.map(child => child.textContent).join("\n"); }
}
function harness(initial) {
  let now = 0, id = 0, value = initial, live = true;
  const timers = new Map(), subscriptions = new Set(), calls = [], root = new Element("main");
  const document = new Element("document"); document.hidden = false; document.activeElement = null;
  document.createElement = tag => { const node = new Element(tag); node.ownerDocument = document; return node; };
  const context = vm.createContext({ console, AbortController, TextDecoder, Uint8Array, document,
    API: "/api/v1", performance: { now: () => now }, state: { snapshot: { source: "owner" } },
    snapshotFresh: () => live, subscribe: fn => { subscriptions.add(fn); return () => subscriptions.delete(fn); },
    setTimeout: (fn, delay) => { timers.set(++id, { fn, at: now + delay }); return id; }, clearTimeout: key => timers.delete(key),
    fetch: async (url, options) => {
      calls.push({ url, options });
      const result = await (typeof value === "function" ? value(url, options) : value);
      if (result instanceof Error) throw result;
      if (result && result.response) return result.response;
      const bytes = new TextEncoder().encode(result && result.raw !== undefined ? result.raw : JSON.stringify(result && result.http ? result.body : result));
      let sent = false;
      return { ok: !(result && result.http), status: result && result.http || 200,
        body: { getReader: () => ({ read: async () => sent ? { done: true } : (sent = true, { done: false, value: bytes }), releaseLock() {} }) } };
    },
  });
  vm.runInContext(fs.readFileSync(path.join(__dirname, "..", "js", "i18n.js"), "utf8"), context);
  vm.runInContext(fs.readFileSync(path.join(__dirname, "..", "js", "components", "owner-queue.js"), "utf8"), context);
  context.root = root;
  const flush = async () => { for (let i = 0; i < 80; ++i) await Promise.resolve(); };
  const nodes = (tag, node = root) => [...(node.tag === tag ? [node] : []), ...node.children.flatMap(child => nodes(tag, child))];
  const click = async node => { if (!node.disabled) node.listeners.click(); await flush(); };
  const advance = async ms => {
    const end = now + ms;
    for (let count = 0; count < 100; ++count) {
      const next = [...timers].filter(([, timer]) => timer.at <= end).sort((a, b) => a[1].at - b[1].at)[0];
      if (!next) { now = end; await flush(); return; }
      now = next[1].at; timers.delete(next[0]); next[1].fn(); await flush();
    }
    throw new Error("Unbounded timers");
  };
  return { context, root, calls, timers, subscriptions, document, nodes, click, advance, flush,
    active: () => document.activeElement,
    translation: key => vm.runInContext("t(" + JSON.stringify(key) + ")", context),
    button: key => nodes("button").find(node => node.textContent === vm.runInContext("t(" + JSON.stringify("owner_queue_" + key) + ")", context)),
    set: next => { value = next; }, setLive: next => { live = next; }, setNow: next => { now = next; },
    start: async () => { context.dispose = vm.runInContext("renderOwnerQueue(root)", context); await flush(); },
    dispose: () => context.dispose(), emit: async () => { subscriptions.forEach(fn => fn()); await flush(); },
    hide: async hidden => { document.hidden = hidden; document.listeners.visibilitychange(); await flush(); },
    text: () => root.textContent };
}

async function select(h) { await h.click(h.button("cancel")); }
async function acknowledge(h) { const ack = h.nodes("input")[0]; ack.checked = true; ack.listeners.change(); await h.flush(); }
async function submit(h) { await select(h); await acknowledge(h); await h.click(h.button("confirm")); }
const mutations = h => h.calls.filter(call => call.options.method !== undefined);

test("queue EN integration dictionary contains the supplied keys (missing keys are an integration failure)", () => {
  const h = harness(queue());
  for (const key of keys) assert.equal(vm.runInContext("typeof I18N.en[" + JSON.stringify(key) + "]", h.context), "string", "Missing integration EN key: " + key);
});

test("mount is explicit and disposal contract is a function", async () => {
  const h = harness(queue()); assert.equal(h.calls.length, 0); await h.start();
  assert.equal(typeof h.context.dispose, "function"); assert.equal(h.calls.length, 1);
  assert.equal(h.calls[0].url, "/api/v1/operations/queue"); assert.equal(mutations(h).length, 0);
  h.dispose(); h.dispose(); assert.equal(h.root.children.length, 0); assert.equal(h.timers.size, 0); assert.equal(h.subscriptions.size, 0);
});

test("raw exact quantities, deadline, local calendar domain, nulls and one-based FIFO are rendered", async () => {
  const value = queue({ waiting_count: 3, durable_live_count: 4, active: entry({ id: "99", position: 0, phase: 4 }),
    waiting: [entry({ id: "31" }), entry({ id: "7", position: 2, civil_open_epoch_s: "1733050800", civil_close_epoch_s: "1733050860" }), entry({ id: "22", position: 3 })] });
  const h = harness(value); await h.start();
  for (const text of ["18446744073709551614", "9007199259740993", "9007199254740995", "1733050800", "null", value.time_basis, value.civil_time_basis]) assert.ok(h.text().includes(text), text);
  assert.equal(h.nodes("button").filter(node => node.textContent === h.translation("owner_queue_cancel")).length, 3);
  assert.ok(h.text().indexOf('"id": "31"') < h.text().indexOf('"id": "7"'));
  assert.ok(h.text().indexOf('"id": "7"') < h.text().indexOf('"id": "22"'));
  assert.match(h.text(), /#1/); assert.match(h.text(), /#3/); assert.equal(mutations(h).length, 0);
});

test("four waiting and four durable total are independent fixed bounds", async () => {
  const waiting = [1, 2, 3, 4].map(position => entry({ id: String(position), position }));
  const h = harness(queue({ waiting, waiting_count: 4, durable_live_count: 4 })); await h.start();
  assert.ok(h.button("cancel"));
  for (const patch of [ { waiting_capacity: 5 }, { durable_live_capacity: 5 }, { waiting_count: 2 }, { durable_live_count: 5 },
    { durable_live_count: 0 }, { waiting: [...waiting, entry({ id: "5", position: 5 })], waiting_count: 5 },
    { active: entry({ id: "8", position: 0, phase: 4 }), waiting, waiting_count: 4, durable_live_count: 4 } ]) {
    const bad = harness(queue(patch)); await bad.start(); assert.equal(bad.button("cancel"), undefined);
  }
});

test("malformed source, counts, types, duplicate identities and positions fail closed", async () => {
  for (const value of [null, {}, queue({ source: "legacy" }), queue({ read_only: false }), queue({ permission: true }),
    queue({ authority: "0".repeat(32) }), queue({ observed_at_us: 9007199254740992 }), queue({ run_token: 7 }),
    queue({ monotonic_valid: false }), queue({ waiting: null }), queue({ clock_valid: "true" }), queue({ boot_id: -1 }),
    queue({ time_basis: "utc" }), queue({ waiting: [entry({ position: 0 })] }), queue({ waiting: [entry({ phase: 2 })] }),
    queue({ active: entry({ id: "9", phase: 7, position: 0 }), durable_live_count: 2 }),
    queue({ waiting: [entry({ requested_ul: 10 })] }), queue({ waiting: [entry({ id: "01" })] }),
    queue({ waiting: [entry({ deadline_reached: null })] }), queue({ waiting: [entry({ remaining_at_observation_us: "4" })] }),
    queue({ waiting: [entry(), entry({ position: 2 })], waiting_count: 2, durable_live_count: 2 }),
    queue({ active: entry({ position: 0, phase: 4 }), durable_live_count: 2 })]) {
    const h = harness(value); await h.start(); assert.equal(h.button("cancel"), undefined, JSON.stringify(value));
    assert.ok(h.text().includes(h.translation("owner_queue_unavailable"))); assert.equal(mutations(h).length, 0);
  }
});

test("null and negative raw deadlines have no fabricated comparisons; observed reached is exact", async () => {
  for (const deadline of [null, "-1"]) {
    const h = harness(queue({ waiting: [entry({ deadline_us: deadline, deadline_reached: null, remaining_at_observation_us: null })] }));
    await h.start(); assert.ok(h.button("cancel")); assert.ok(h.text().includes('"deadline_reached": null'));
  }
  const h = harness(queue({ waiting: [entry({ deadline_us: queue().observed_at_us, deadline_reached: true, remaining_at_observation_us: "0" })] }));
  await h.start(); assert.ok(h.text().includes('"deadline_reached": true'));
  h.set(new Error("offline")); await h.advance(5000); assert.ok(h.text().includes('"remaining_at_observation_us": "0"'));
  assert.equal(h.button("cancel").disabled, true);
});

test("HTTP errors, unavailable source and non-owner live state never become empty", async () => {
  for (const value of [{ http: 503, body: { error: "queue_unavailable" } }, { http: 404, body: {} }, new Error("offline")]) {
    const h = harness(value); await h.start(); assert.ok(h.text().includes(h.translation("owner_queue_unavailable")));
    assert.equal(h.button("cancel"), undefined); assert.equal(mutations(h).length, 0);
  }
  const h = harness(queue()); h.context.state.snapshot.source = "legacy"; await h.start(); assert.equal(h.calls.length, 0);
  h.context.state.snapshot.source = "owner"; await h.emit(); assert.equal(h.calls.length, 1);
  h.setLive(false); await h.emit(); assert.equal(h.button("cancel").disabled, true);
  const count = h.calls.length; await h.advance(60000); assert.equal(h.calls.length, count);
});

test("no clicks, review and acknowledgement never issue mutations; confirmation is nested and unchecked", async () => {
  const h = harness(queue()); await h.start(); await select(h);
  assert.equal(h.nodes("fieldset").length, 1); assert.equal(h.nodes("input")[0].checked, false);
  assert.equal(h.button("confirm").disabled, true); assert.match(h.text(), new RegExp(authority));
  assert.match(h.text(), /id=9007199254740993/); assert.match(h.text(), /zone_id=9007199254740995/);
  await acknowledge(h); assert.equal(h.button("confirm").disabled, false); assert.equal(mutations(h).length, 0);
  await h.click(h.button("dismiss")); assert.equal(h.nodes("fieldset").length, 0); assert.equal(mutations(h).length, 0);
});

test("cancel review focuses Dismiss and Escape restores focus to the safe heading without mutation", async () => {
  const h = harness(queue()); await h.start(); await select(h);
  assert.equal(h.active(), h.button("dismiss"));
  const confirmation = h.nodes("fieldset")[0];
  let prevented = false;
  confirmation.listeners.keydown({ key: "Escape", preventDefault: () => { prevented = true; }, stopPropagation() {} });
  await h.flush();
  assert.equal(prevented, true);
  assert.equal(h.nodes("fieldset").length, 0);
  const heading = h.nodes("h3")[0];
  assert.equal(heading.tabIndex, -1);
  assert.equal(h.active(), heading);
  assert.equal(mutations(h).length, 0);
});

test("deliberate confirmed cancellation sends EXACT authority and stable ID once despite double click", async () => {
  const reply = deferred(), h = harness((url, options) => options.method ? reply.promise : queue());
  await h.start(); await select(h); await acknowledge(h); const confirm = h.button("confirm");
  await h.click(confirm); await h.click(confirm); assert.equal(mutations(h).length, 1);
  assert.equal(mutations(h)[0].url, "/api/v1/operations/cancel-queued");
  assert.deepEqual(JSON.parse(mutations(h)[0].options.body), { authority, id: entry().id });
  reply.resolve({ authority, id: entry().id, queued_cancellation: "committed", physical_isolation_confirmed: false }); await h.flush();
  assert.ok(h.text().includes(h.translation("owner_queue_cancelled"))); assert.equal(mutations(h).length, 1);
});

test("queued-to-active race returns not_queued and NEVER falls back to STOP", async () => {
  const h = harness((url, options) => options.method ? { http: 409, body: { error: "not_queued" } } : queue());
  await h.start(); await submit(h); assert.ok(h.text().includes(h.translation("owner_queue_not_queued")));
  assert.equal(mutations(h).length, 1); assert.equal(h.calls.some(call => /stop|abort|arm|start|config|resume/.test(call.url)), false);
});

test("owner swap is refused; lost reply, storage fault and malformed acknowledgement stay ambiguous and read-only", async () => {
  for (const response of [{ http: 409, body: { error: "owner_changed" } }, new Error("lost reply"),
    { http: 503, body: { error: "cancel_commit_unknown" } }, { http: 503, body: { error: "cancel_unavailable" } },
    { authority, id: "5", queued_cancellation: "committed", physical_isolation_confirmed: false },
    { authority, id: entry().id, queued_cancellation: "committed", physical_isolation_confirmed: true }]) {
    const h = harness((url, options) => options.method ? response : queue()); await h.start(); await submit(h);
    const changed = response && response.http === 409;
    assert.ok(h.text().includes(h.translation(changed ? "owner_queue_owner_changed" : "owner_queue_ambiguous")));
    assert.equal(mutations(h).length, 1); assert.equal(h.nodes("fieldset").length, 0);
    if (!changed) assert.equal(h.button("cancel").disabled, true);
    await h.advance(10000); assert.equal(mutations(h).length, 1);
  }
});

test("freshness uses request start, repeated source observations and tiny source advances cannot renew", async () => {
  const pending = deferred(), h = harness(pending.promise); await h.start(); await h.advance(2500); pending.resolve(queue()); await h.flush();
  await h.advance(2499); assert.equal(h.button("cancel").disabled, false);
  await h.advance(1); assert.equal(h.button("cancel").disabled, true);
  const repeated = harness(queue()); await repeated.start(); await repeated.advance(5000);
  assert.equal(repeated.button("cancel").disabled, true);
  repeated.set(queue({ observed_at_us: "9007199254740994", waiting: [entry({ remaining_at_observation_us: "4999999" })] }));
  await repeated.advance(2000); assert.equal(repeated.button("cancel").disabled, true);
});

test("source regression latches within a run; new run resets evidence but retired tokens cannot return", async () => {
  const h = harness(queue()); await h.start();
  h.set(queue({ observed_at_us: "9007199254740992", waiting: [entry({ remaining_at_observation_us: "5000001" })] }));
  await h.advance(2000); assert.equal(h.button("cancel").disabled, true);
  h.set(queue()); await h.advance(2000); assert.equal(h.button("cancel").disabled, true);
  h.set(queue({ run_token: "15", observed_at_us: "2", waiting: [entry({ deadline_us: "12", remaining_at_observation_us: "10" })] }));
  await h.advance(2000); assert.equal(h.button("cancel").disabled, false);
  h.set(queue()); await h.advance(2000); assert.equal(h.button("cancel").disabled, true);
});

test("fresh owner time restores freshness after long visibility and connection gaps", async () => {
  for (const hidden of [true, false]) {
    const h = harness(queue()); await h.start();
    if (hidden) await h.hide(true); else { h.setLive(false); await h.emit(); }
    await h.advance(20000);
    h.set(queue({ observed_at_us: "9007199274740993", waiting: [entry({ deadline_reached: true, remaining_at_observation_us: "0" })] }));
    if (hidden) await h.hide(false); else { h.setLive(true); await h.emit(); }
    assert.equal(h.button("cancel").disabled, false);
    assert.equal(mutations(h).length, 0);
  }
});

test("ordinary observation updates preserve unchanged confirmation and acknowledgement", async () => {
  const h = harness(queue()); await h.start(); await select(h); await acknowledge(h);
  h.set(queue({ observed_at_us: "9007199256740993", waiting: [entry({ remaining_at_observation_us: "3000000" })] }));
  await h.advance(2000);
  assert.equal(h.nodes("fieldset").length, 1);
  assert.equal(h.nodes("input")[0].checked, true);
  assert.equal(h.button("confirm").disabled, false);
  assert.equal(mutations(h).length, 0);
  h.set((url, options) => options.method ? {
    authority, id: entry().id, queued_cancellation: "committed", physical_isolation_confirmed: false,
  } : queue({ observed_at_us: "9007199256740993", waiting: [entry({ remaining_at_observation_us: "3000000" })] }));
  await h.click(h.button("confirm"));
  assert.equal(mutations(h).length, 1);
});

test("source changes, row movement and readonly transitions invalidate confirmation", async () => {
  for (const patch of [{ authority: "abcdef1234567890abcdef1234567890" }, { run_token: "8" }, { boot_id: 8 },
    { waiting: [entry({ requested_ul: "9" })] }, { store_fenced: true }, { run_frozen: true }, { run_revoked: true },
    { control_suspended: true }, { recovery_required: true }, { recovery_commands_pending: true }, { store_ready: false },
    { waiting: [], waiting_count: 0, active: entry({ position: 0, phase: 4 }) }]) {
    const h = harness(queue()); await h.start(); await select(h); await acknowledge(h);
    const confirm = h.button("confirm"); h.set(queue(patch)); await h.advance(2000);
    assert.equal(h.nodes("fieldset").length, 0); await h.click(confirm); assert.equal(mutations(h).length, 0);
  }
});

test("hidden, disconnected, expired and disposed confirmations cannot submit", async () => {
  for (const action of [async h => h.hide(true), async h => { h.setLive(false); await h.emit(); }, async h => h.advance(5000), async h => h.dispose()]) {
    const h = harness(queue()); await h.start(); await select(h); await acknowledge(h); const confirm = h.button("confirm");
    await action(h); await h.click(confirm); assert.equal(mutations(h).length, 0);
  }
});

test("reads are single flight; hidden or disposed late responses cannot render or restart work", async () => {
  for (const dispose of [false, true]) {
    const pending = deferred(), h = harness(pending.promise); await h.start(); await h.emit(); await h.emit();
    assert.equal(h.calls.length, 1); assert.ok(h.timers.size <= 1);
    if (dispose) h.dispose(); else await h.hide(true);
    pending.resolve(queue()); await h.flush(); assert.equal(h.button("cancel"), undefined);
    const count = h.calls.length; await h.advance(20000); assert.equal(h.calls.length, count); assert.equal(h.timers.size, 0);
  }
});

test("frequent fresh subscriptions neither starve polling nor cancel an in-flight body deadline", async () => {
  const h = harness(queue()); await h.start();
  for (let i = 0; i < 10; ++i) { await h.advance(100); await h.emit(); }
  const pending = deferred(); h.set(pending.promise);
  for (let i = 0; i < 10; ++i) { await h.advance(100); await h.emit(); }
  assert.equal(h.calls.length, 2);
  for (let i = 0; i < 30; ++i) { await h.advance(100); await h.emit(); }
  assert.equal(h.calls[1].options.signal.aborted, true); assert.ok(h.timers.size <= 1);
  assert.equal(h.button("cancel").disabled, true); assert.equal(mutations(h).length, 0);
});

test("confirmation expires during a slow refresh without extending its whole-body deadline", async () => {
  const h = harness(queue()); await h.start(); await h.advance(3500);
  await select(h); await acknowledge(h);
  h.set(deferred().promise); await h.advance(500);
  assert.equal(h.nodes("fieldset").length, 1); assert.ok(h.timers.size <= 1); await h.advance(1000);
  assert.equal(h.nodes("fieldset").length, 0); assert.equal(h.button("cancel").disabled, true);
  await h.advance(2000); assert.equal(h.calls.at(-1).options.signal.aborted, true);
});

test("confirmation cannot overlap a GET or steal its body deadline", async () => {
  const h = harness(queue()); await h.start(); await select(h); await acknowledge(h);
  const confirm = h.button("confirm"), pending = deferred(); h.set(pending.promise);
  await h.advance(2000); await h.click(confirm); assert.equal(mutations(h).length, 0); assert.ok(h.timers.size <= 1);
  pending.resolve(queue()); await h.flush();
  assert.equal(mutations(h).length, 0); assert.equal(h.button("confirm").disabled, false);
});

test("whole-body deadline and 6144-byte limit fail closed with one timer", async () => {
  const h = harness({ raw: " ".repeat(6145) }); await h.start(); assert.equal(h.button("cancel"), undefined);
  const pending = deferred(), slow = harness(pending.promise); await slow.start();
  await slow.advance(3000); assert.equal(slow.button("cancel"), undefined); assert.ok(slow.timers.size <= 1);
  pending.resolve(queue()); await slow.flush(); assert.equal(slow.button("cancel"), undefined);
});

test("body stalls after successful headers are bounded and late body cannot publish", async () => {
  const pending = deferred(); let released = false, first = true;
  const h = harness({ response: { ok: true, status: 200, body: { getReader: () => ({
    read: () => first ? (first = false, pending.promise) : Promise.resolve({ done: true }), releaseLock: () => { released = true; }
  }) } } });
  await h.start(); assert.equal(h.calls.length, 1); await h.advance(3000);
  assert.equal(h.calls[0].options.signal.aborted, true); assert.equal(h.button("cancel"), undefined); assert.ok(h.timers.size <= 1);
  pending.resolve({ done: false, value: new TextEncoder().encode(JSON.stringify(queue())) }); await h.flush();
  assert.equal(released, true); assert.equal(h.button("cancel"), undefined);
});

test("6144 bytes are accepted exactly and unknown unvalidated extras are not displayed", async () => {
  const value = queue({ ignored_safety_claim: "fabricated assurance" });
  const json = JSON.stringify(value), h = harness({ raw: json + " ".repeat(6144 - Buffer.byteLength(json)) });
  await h.start(); assert.ok(h.button("cancel")); assert.doesNotMatch(h.text(), /fabricated assurance/);
  assert.equal(h.nodes("pre")[0].style.overflowWrap, "anywhere");
});

test("a slow POST timeout is ambiguous, never retried, and refreshes read-only", async () => {
  const pending = deferred(), h = harness((url, options) => options.method ? pending.promise : queue());
  await h.start(); await submit(h); await h.advance(3000);
  assert.ok(h.text().includes(h.translation("owner_queue_ambiguous"))); assert.equal(mutations(h).length, 1);
  assert.equal(h.button("cancel").disabled, true); assert.ok(h.timers.size <= 1);
  pending.resolve({ authority, id: entry().id, queued_cancellation: "committed", physical_isolation_confirmed: false }); await h.flush();
  assert.ok(h.text().includes(h.translation("owner_queue_ambiguous"))); await h.advance(10000); assert.equal(mutations(h).length, 1);
});

test("hiding during POST invalidates confirmation and retains ambiguity after reconnect", async () => {
  const pending = deferred(), h = harness((url, options) => options.method ? pending.promise : queue());
  await h.start(); await submit(h); await h.hide(true);
  pending.resolve({ authority, id: entry().id, queued_cancellation: "committed", physical_isolation_confirmed: false }); await h.flush();
  assert.ok(h.text().includes(h.translation("owner_queue_ambiguous"))); await h.hide(false); await h.advance(2000);
  assert.equal(mutations(h).length, 1); assert.equal(h.button("cancel").disabled, true);
});

test("invalid monotonic evidence preserves raw domain/nulls but cannot enable cancellation", async () => {
  const h = harness(queue({ monotonic_valid: false, observed_at_us: null,
    waiting: [entry({ deadline_reached: null, remaining_at_observation_us: null })] }));
  await h.start(); assert.equal(h.button("cancel").disabled, true); assert.ok(h.text().includes('"observed_at_us": null'));
  assert.ok(h.text().includes(queue().time_basis)); assert.equal(mutations(h).length, 0);
});

test("no active owner run and readonly flags never authorize cancellation", async () => {
  for (const patch of [{ run_owned: false }, { run_token: "0" }, { run_frozen: true }, { run_revoked: true },
    { control_suspended: true }, { recovery_required: true }, { recovery_commands_pending: true }, { store_fenced: true }, { store_ready: false }]) {
    const h = harness(queue(patch)); await h.start(); assert.equal(h.button("cancel").disabled, true); assert.equal(mutations(h).length, 0);
  }
});

test("reconnection reads only GET and browser clock regression cannot rejuvenate data", async () => {
  const h = harness(queue()); await h.start(); await select(h); await acknowledge(h); await h.hide(true);
  const count = h.calls.length; await h.advance(10000); assert.equal(h.calls.length, count);
  h.set(queue({ observed_at_us: "9007199264740993", waiting: [entry({ deadline_reached: true, remaining_at_observation_us: "0" })] }));
  await h.hide(false); assert.equal(h.calls.length, count + 1); assert.equal(mutations(h).length, 0); assert.equal(h.nodes("fieldset").length, 0);
  h.setNow(-1); await h.emit(); assert.equal(h.button("cancel").disabled, true);
});

test("component never touches storage or other mutation APIs", () => {
  const source = fs.readFileSync(path.join(__dirname, "..", "js", "components", "owner-queue.js"), "utf8");
  assert.doesNotMatch(source, /localStorage|sessionStorage|postJson|setState|\/operations\/(stop|abort|start)|\/control\//);
});
