const { test } = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");

const accepted = { abort_requested: true, completion: "pending", control_suspended: true,
  recovery_required: false, recovery_commands_pending: true, durable_result: 0, ready: false, durable: true };
const deferred = () => { let resolve, reject; const promise = new Promise((a, b) => { resolve = a; reject = b; }); return { promise, resolve, reject }; };
class Element {
  constructor(tag) { this.tag = tag; this.children = []; this.listeners = {}; this.ownText = ""; }
  appendChild(child) { this.children.push(child); return child; }
  setAttribute(key, value) { this[key] = value; }
  addEventListener(key, fn) { this.listeners[key] = fn; }
  set textContent(value) { this.ownText = value; this.children = []; }
  get textContent() { return this.ownText + this.children.map(child => child.textContent).join("\n"); }
}
function harness() {
  const root = new Element("aside"), calls = [], timers = new Map(), subscriptions = new Set();
  let live = false, reply = { ok: true, json: async () => accepted }, timer = 0;
  const context = vm.createContext({ document: { createElement: tag => new Element(tag) }, AbortController,
    API: "/api/v1", state: { snapshot: null }, snapshotFresh: () => live,
    subscribe: fn => { subscriptions.add(fn); return () => subscriptions.delete(fn); },
    setTimeout: fn => { timers.set(++timer, fn); return timer; }, clearTimeout: id => timers.delete(id),
    fetch: async (url, options) => { calls.push({ url, options }); return typeof reply === "function" ? reply(url, options) : reply; }, root });
  for (const file of ["i18n.js", "components/safety-controls.js"]) {
    vm.runInContext(fs.readFileSync(path.join(__dirname, "..", "js", file), "utf8"), context, { filename: file });
  }
  const flush = async () => { for (let i = 0; i < 30; i++) await Promise.resolve(); };
  const nodes = (tag, node = root) => [...(node.tag === tag ? [node] : []), ...node.children.flatMap(child => nodes(tag, child))];
  return { root, calls, context, timers, subscriptions, nodes, flush,
    start: () => { context.dispose = vm.runInContext("renderSafetyControls(root)", context); },
    dispose: () => context.dispose(), reply: value => { reply = value; },
    abort: () => nodes("button")[0], stop: () => nodes("button")[1],
    click: async node => { if (!node.disabled) node.listeners.click?.(); await flush(); },
    emit: async fresh => { live = fresh; subscriptions.forEach(fn => fn()); await flush(); },
    timeout: async () => { for (const [id, fn] of [...timers]) { timers.delete(id); fn(); } await flush(); } };
}

test("shell loads safety component before app and pins it outside route sections and forms", () => {
  const html = fs.readFileSync(path.join(__dirname, "..", "index.html"), "utf8");
  const app = fs.readFileSync(path.join(__dirname, "..", "js", "app.js"), "utf8");
  assert.ok(html.indexOf('id="safety-controls"') > html.indexOf("</main>"), "pinned STOP mounts outside main");
  assert.ok(html.indexOf('id="safety-controls"') < html.indexOf('<footer id="footer-ts"'), "pinned STOP precedes the footer clock");
  assert.ok(html.indexOf("js/components/safety-controls.js") < html.indexOf("js/app.js"));
  assert.match(app, /renderSafetyControls\(document.getElementById\("safety-controls"\)\)/);
});

test("mount and observation changes expose only the global ABORT, never a STOP target", async () => {
  const h = harness(); h.start();
  assert.equal(h.abort().type, "button"); assert.equal(h.stop(), undefined);
  assert.equal(h.abort().disabled, false);
  for (const snapshot of [null, { source: "legacy" }, { source: "owner", active: { id: "1" } },
    { source: "owner", authority: "changed", active: { id: "2" } }]) {
    h.context.state.snapshot = snapshot; await h.emit(true);
  }
  assert.equal(h.calls.length, 0); assert.equal(h.nodes("button").length, 1);
});

test("ABORT remains available with stale or missing owner and sends only the strict global request", async () => {
  const h = harness(); h.start(); await h.click(h.abort());
  assert.equal(h.calls.length, 1); assert.equal(h.calls[0].url, "/api/v1/operations/abort");
  assert.equal(h.calls[0].options.body, "{}"); assert.equal(h.calls[0].options.method, "POST");
  assert.equal(h.calls[0].options.redirect, "error");
  assert.match(h.root.textContent, /accepted; completion pending/);
  assert.match(h.root.textContent, /Physical isolation is unconfirmed/);
  assert.equal(h.abort().disabled, false);
});

test("shared abort notification fences synchronously before fetch and settles without replay", async () => {
  for (const outcome of ["accepted", "lost", "timeout"]) {
    const h = harness(), observations = [];
    h.context.observeAbort = () => observations.push({
      calls: h.calls.length,
      generation: vm.runInContext("safetyAbort.generation", h.context),
      pending: vm.runInContext("safetyAbort.pending", h.context),
    });
    vm.runInContext("safetyAbort.listeners.add(observeAbort)", h.context);
    if (outcome === "lost") h.reply(() => { throw new Error("offline"); });
    if (outcome === "timeout") h.reply(() => new Promise(() => {}));
    h.start(); await h.click(h.abort());
    assert.deepEqual(observations[0], { calls: 0, generation: 1, pending: 1 });
    if (outcome === "timeout") await h.timeout();
    assert.deepEqual(observations.at(-1), { calls: 1, generation: 1, pending: 0 });
    assert.equal(h.calls.length, 1);
  }
});

test("a failing abort observer cannot delay or prevent the protective request", async () => {
  const h = harness();
  h.context.console = { error: () => {} };
  vm.runInContext('safetyAbort.listeners.add(() => { throw new Error("broken observer"); })', h.context);
  h.start(); await h.click(h.abort());
  assert.equal(h.calls.length, 1);
  assert.match(h.root.textContent, /accepted; completion pending/);
  assert.equal(vm.runInContext("safetyAbort.pending", h.context), 0);
});

test("in-flight duplicates are suppressed and routing/owner changes do not dispatch or retarget", async () => {
  const waiting = deferred(), h = harness(); h.reply(() => waiting.promise); h.start();
  const abort = h.abort(); await h.click(abort); await h.click(abort);
  h.context.state.snapshot = { source: "owner", authority: "new" }; await h.emit(true);
  await h.emit(false); assert.equal(h.calls.length, 1); assert.equal(abort.disabled, true);
  waiting.resolve({ ok: true, json: async () => accepted }); await h.flush();
  assert.equal(h.calls.length, 1); assert.equal(abort.disabled, false);
});

test("incomplete dispatch/persistence diagnostics never become completion or isolation", async () => {
  const h = harness(); h.reply({ ok: false, json: async () => ({ ...accepted, error: "abort_incomplete", durable_result: 6 }) });
  h.start(); await h.click(h.abort());
  assert.match(h.root.textContent, /ABORT ALL incomplete/); assert.match(h.root.textContent, /durable_result=6/);
  assert.doesNotMatch(h.root.textContent, /accepted; completion pending/); assert.equal(h.calls.length, 1);
});

test("network errors, HTTP refusals and malformed acknowledgements remain unknown without replay", async () => {
  for (const reply of [() => { throw new Error("offline"); }, { ok: false, json: async () => ({ error: "abort_unavailable" }) },
    { ok: true, json: async () => null }, { ok: true, json: async () => ({ ...accepted, completion: "done" }) },
    { ok: true, json: async () => ({ ...accepted, control_suspended: false }) },
    { ok: true, json: async () => { throw new Error("bad JSON"); } }]) {
    const h = harness(); h.reply(reply); h.start(); await h.click(h.abort());
    assert.match(h.root.textContent, /outcome unknown/); await h.emit(true); await h.emit(false); await h.timeout();
    assert.equal(h.calls.length, 1); assert.equal(h.abort().disabled, false);
  }
});

test("whole-response timeout aborts hung headers or body; late responses cannot overwrite uncertainty", async () => {
  for (const hungBody of [false, true]) {
    const waiting = deferred(), h = harness();
    h.reply(hungBody ? { ok: true, json: () => waiting.promise } : () => waiting.promise);
    h.start(); await h.click(h.abort()); await h.timeout();
    assert.equal(h.calls[0].options.signal.aborted, true); assert.equal(h.abort().disabled, false);
    assert.match(h.root.textContent, /outcome unknown/);
    waiting.resolve(hungBody ? accepted : { ok: true, json: async () => accepted }); await h.flush();
    assert.match(h.root.textContent, /outcome unknown/); assert.equal(h.calls.length, 1);
  }
});

test("another attempt after uncertainty is deliberate, global, and never enables control", async () => {
  const h = harness(); h.reply(() => { throw new Error("lost"); }); h.start(); await h.click(h.abort());
  h.reply({ ok: true, json: async () => accepted }); await h.emit(true); assert.equal(h.calls.length, 1);
  await h.click(h.abort()); assert.equal(h.calls.length, 2);
  assert.ok(h.calls.every(call => call.url === "/api/v1/operations/abort" && call.options.body === "{}"));
});

test("dispose removes subscription and timer and prevents dispatch from retained button", async () => {
  const waiting = deferred(), h = harness(); h.reply(() => waiting.promise); h.start();
  const abort = h.abort(); await h.click(abort); h.dispose(); h.dispose();
  assert.equal(h.calls[0].options.signal.aborted, true); assert.equal(h.timers.size, 0);
  assert.equal(h.subscriptions.size, 0); assert.equal(h.root.children.length, 0);
  waiting.resolve({ ok: true, json: async () => accepted }); await h.flush(); await h.click(abort);
  assert.equal(h.calls.length, 1); assert.equal(h.root.children.length, 0);
});
