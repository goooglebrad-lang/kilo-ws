const { test } = require("node:test");
const assert = require("node:assert/strict");
const vm = require("node:vm");
const fs = require("node:fs");
const path = require("node:path");

class Element {
  constructor(tag) { this.tag = tag; this.children = []; this.listeners = {}; this.ownText = ""; }
  appendChild(node) { this.children.push(node); return node; }
  setAttribute(name, value) { this[name] = value; }
  addEventListener(name, fn) { this.listeners[name] = fn; }
  set textContent(value) { this.ownText = value; this.children = []; }
  get textContent() { return this.ownText + this.children.map(node => node.textContent).join("\n"); }
  set innerHTML(value) { this.textContent = value; }
}

function harness() {
  const el = new Element("main"), calls = [], publications = [];
  const routes = { "/config/owner": { attached: false, available: false, durable: false },
    "/devices": { devices: [{ id: "ccu", online: true }, { id: "pc", online: true }] },
    "/check-runs": { run_id: 1, status: "idle", planned: [], results: [] } };
  let submit = async () => ({ status: "running", run_id: 1 });
  let now = 0, timerId = 0;
  const timers = new Map();
  const documentListeners = new Map();
  const location = { hash: "#system-checks" };
  const context = vm.createContext({ AbortController, location, diagnosticsChecksFocus: null,
    safetyAbort: { generation: 0, pending: 0, listeners: new Set() },
    performance: { now: () => now },
    setTimeout: (fn, delay) => { timers.set(++timerId, { fn, at: now + delay }); return timerId; },
    clearTimeout: id => timers.delete(id), document: { hidden: false,
    addEventListener: (name, fn) => documentListeners.set(name, fn),
    removeEventListener: (name, fn) => { if (documentListeners.get(name) === fn) documentListeners.delete(name); },
    getElementById: () => el,
    createElement: tag => new Element(tag), createTextNode: text => {
      const node = new Element("text"); node.textContent = text; return node;
    } }, setState(value) { publications.push(value); }, console,
    fetch: async (url, options = {}) => {
      const route = url.replace("/api/v1", ""); calls.push({ route, ...options });
      const result = options.method === "POST" ? await submit(route, JSON.parse(options.body)) :
        typeof routes[route] === "function" ? await routes[route]() : routes[route];
      if (result instanceof Error) throw result;
      if (result && result.testBody) return { ok: true, status: 200, json: () => result.testBody };
      return { ok: !result.httpStatus, status: result.httpStatus || 200, json: async () => result };
    } });
  for (const file of ["i18n.js", "api.js", "sections/system-checks.js"]) vm.runInContext(
    fs.readFileSync(path.join(__dirname, "..", "js", file), "utf8"), context);
  const all = (node = el) => [node, ...node.children.flatMap(all)];
  const button = text => all().find(node => node.tag === "button" && node.textContent === text);
  const click = text => button(text).listeners.click();
  const consent = () => all().find(node => node.tag === "input");
  const posts = () => calls.filter(call => call.method === "POST");
  return { context, el, calls, routes, all, button, click, consent, posts, location, timers, publications, documentListeners,
    renderReport: data => { context.testReport = data; vm.runInContext("renderCheckReport(document.getElementById('report'), testReport)", context); },
    advance: ms => { now += ms; for (const [id, timer] of timers) if (timer.at <= now) { timers.delete(id); timer.fn(); } },
    start: () => vm.runInContext("loadSystemChecks()", context),
    leave: () => vm.runInContext("leaveSystemChecks()", context),
    submit: fn => { submit = fn; } };
}
const review = "Review selected checks", run = "Confirm and run reviewed checks";
const deferred = () => { let resolve; const promise = new Promise(done => { resolve = done; }); return { promise, resolve }; };
const flush = async () => { for (let i = 0; i < 30; i++) await Promise.resolve(); };

test("ABORT consumes an existing review and pending prevents a new review", async () => {
  const h = harness(); await h.start(); await h.click("Minimal"); await h.click(review);
  assert.equal(h.button(run).disabled, false);
  const abort = h.context.safetyAbort;
  abort.generation++; abort.pending++; for (const listener of abort.listeners) listener();
  assert.equal(h.button(run).disabled, true); await h.click(review); await h.click(run);
  abort.pending--; for (const listener of abort.listeners) listener();
  assert.equal(h.button(run).disabled, true); assert.equal(h.posts().length, 0);
  await h.click(review); assert.equal(h.button(run).disabled, false);
  h.leave(); assert.equal(abort.listeners.size, 0);
});

test("ABORT invalidates review and fences delayed owner preflight across completion and navigation", async () => {
  for (const scenario of ["pending", "completed", "leave"]) {
    const h = harness(); await h.start(); await h.click("Minimal"); await h.click(review);
    const owner = deferred(); h.routes["/config/owner"] = owner.promise;
    const action = h.click(run); await flush();
    const abort = h.context.safetyAbort;
    abort.generation++; abort.pending++; for (const listener of abort.listeners) listener();
    if (scenario !== "pending") { abort.pending--; for (const listener of abort.listeners) listener(); }
    if (scenario === "leave") { h.leave(); assert.equal(abort.listeners.size, 0); }
    owner.resolve({ attached: false, available: false, durable: false }); await action; await flush();
    assert.equal(h.posts().length, 0);
    if (scenario !== "leave") {
      assert.equal(h.button(run).disabled, true);
      if (scenario === "pending") {
        await h.click(review); assert.equal(h.button(run).disabled, true);
        abort.pending--; for (const listener of abort.listeners) listener();
      }
      assert.equal(h.button(run).disabled, true);
      await h.click(review); assert.equal(h.button(run).disabled, false);
    }
    h.leave(); assert.equal(abort.listeners.size, 0);
  }
});

test("qualified running report blocks starts even after its cancellation freshness expires", async () => {
  const h = harness(); h.routes["/check-runs"].status = "running"; await h.start();
  await h.click("Minimal"); await h.click(review); h.advance(6000);
  assert.equal(h.button(run).disabled, true); await h.click(run); assert.equal(h.posts().length, 0);
});

test("failed, malformed and timed-out refreshes invalidate idle review until a fresh report and review", async () => {
  for (const failure of ["error", "malformed", "timeout"]) {
    const h = harness(); await h.start(); await h.click("Minimal"); await h.click(review);
    const pending = deferred();
    h.routes["/check-runs"] = failure === "error" ? new Error("offline") : failure === "malformed" ? {} : pending.promise;
    const refresh = h.click("Refresh check report"); await flush();
    if (failure === "timeout") h.advance(3000);
    await refresh;
    assert.equal(h.button(review).disabled, true); assert.equal(h.button(run).disabled, true);
    await h.click(review); await h.click(run); assert.equal(h.posts().length, 0);
    h.routes["/check-runs"] = { run_id: 1, status: "idle", planned: [], results: [] };
    await h.click("Refresh check report");
    assert.equal(h.button(review).disabled, false); assert.equal(h.button(run).disabled, true);
    await h.click(review); assert.equal(h.button(run).disabled, false);
    pending.resolve({ run_id: 2, status: "idle", planned: [], results: [] });
    h.leave(); assert.equal(h.timers.size, 0);
  }
});

test("report expiration during owner preflight prevents dispatch and requires refresh", async () => {
  const h = harness(); await h.start(); await h.click("Minimal"); await h.click(review);
  h.advance(4000);
  const owner = deferred(); h.routes["/config/owner"] = owner.promise;
  const action = h.click(run); await flush(); h.advance(2000);
  owner.resolve({ attached: false, available: false, durable: false }); await action;
  assert.equal(h.posts().length, 0); assert.equal(h.button(review).disabled, true);
  assert.match(h.el.textContent, /report is stale or unavailable/i);
  await h.click("Refresh check report"); await h.click(review);
  assert.equal(h.button(run).disabled, false); h.leave();
});

test("hidden page invalidates report and fences refresh and owner responses across visibility changes", async () => {
  for (const phase of ["review", "refresh", "owner"]) {
    const h = harness(); await h.start(); await h.click("Minimal"); await h.click(review);
    const pending = deferred(); let action;
    if (phase === "refresh") { h.routes["/check-runs"] = pending.promise; action = h.click("Refresh check report"); await flush(); }
    if (phase === "owner") { h.routes["/config/owner"] = pending.promise; action = h.click(run); await flush(); }
    h.context.document.hidden = true; h.documentListeners.get("visibilitychange")();
    h.context.document.hidden = false; h.documentListeners.get("visibilitychange")();
    if (action) {
      pending.resolve(phase === "owner" ? { attached: false, available: false, durable: false } :
        { run_id: 1, status: "idle", planned: [], results: [] });
      await action;
    }
    assert.equal(h.button(review).disabled, true); await h.click(review); await h.click(run);
    assert.equal(h.posts().length, 0);
    h.routes["/check-runs"] = { run_id: 1, status: "idle", planned: [], results: [] };
    await h.click("Refresh check report"); await h.click(review); assert.equal(h.button(run).disabled, false);
    h.leave(); assert.equal(h.documentListeners.size, 0); assert.equal(h.timers.size, 0);
  }
});

test("hidden and cross-visibility running reports cannot authorize legacy cancellation", async () => {
  const running = { run_id: 7, status: "running", planned: [1, 2],
    results: [{ id: 1, pass: true, skipped: false, supported: true }] };
  for (const phase of ["initial-hidden", "initial-inflight", "owner-inflight", "refresh-hidden", "refresh-inflight", "hide-after-read"]) {
    const h = harness(); const pending = deferred();
    h.routes["/check-runs"] = running;
    const visibility = hidden => { h.context.document.hidden = hidden; h.documentListeners.get("visibilitychange")(); };
    if (phase === "initial-hidden") h.context.document.hidden = true;
    if (phase === "initial-inflight") h.routes["/check-runs"] = pending.promise;
    if (phase === "owner-inflight") h.routes["/config/owner"] = pending.promise;
    const loading = h.start(); await flush();
    if (phase === "initial-inflight" || phase === "owner-inflight") {
      visibility(true); visibility(false);
      pending.resolve(phase === "initial-inflight" ? running : { attached: false, available: false, durable: false });
    }
    await loading;
    if (phase === "initial-hidden") visibility(false);
    if (phase === "refresh-hidden" || phase === "refresh-inflight") {
      if (phase === "refresh-hidden") visibility(true);
      h.routes["/check-runs"] = pending.promise;
      const refresh = h.click("Refresh check report"); await flush();
      if (phase === "refresh-inflight") visibility(true);
      visibility(false); pending.resolve(running); await refresh;
    }
    if (phase === "hide-after-read") { visibility(true); visibility(false); }
    assert.equal(h.button("Cancel run").disabled, true, phase);
    await h.click("Cancel run"); assert.equal(h.posts().length, 0, phase);
    h.routes["/check-runs"] = running;
    await h.click("Refresh check report");
    assert.equal(h.button("Cancel run").disabled, false, phase);
    h.leave(); assert.equal(h.documentListeners.size, 0); assert.equal(h.timers.size, 0);
  }
});

test("owner gate retry recovers without dispatch and preserves reviewed draft", async () => {
  const h = harness(); h.routes["/config/owner"] = new Error("offline"); await h.start();
  await h.click("Medium"); await h.click(review);
  assert.equal(h.button(run).disabled, true); assert.match(h.el.textContent, /Execution is unavailable/);
  h.routes["/config/owner"] = { attached: false, available: false, durable: false };
  const before = h.calls.length; await h.click("Retry check service availability");
  assert.deepEqual(h.calls.slice(before).map(call => call.route), ["/config/owner"]);
  assert.equal(h.button("Medium")["aria-pressed"], "true");
  assert.equal(h.button(run).disabled, false); assert.match(h.el.textContent, /Confirm to submit once/);
  assert.doesNotMatch(h.el.textContent, /offline/); assert.equal(h.posts().length, 0);
});

test("setup origin only changes the return link and makes no writes", async () => {
  const h = harness();
  h.location.pathname = "/"; h.location.search = "?keep=1";
  h.context.setupChecksContext = { stage: "checks" };
  await h.start();
  const back = h.all().find(node => node.tag === "a");
  assert.equal(back.href, "#configuration");
  assert.equal(back.textContent, "Return to setup checklist");
  assert.equal(h.posts().length, 0);
});

test("owner gate retry fails closed for failures and unqualified owner values", async () => {
  for (const value of [new Error("offline"), {}, { attached: false, available: false },
    { attached: true, available: false, durable: false }, { attached: false, available: false, durable: true }]) {
    const h = harness(); h.routes["/config/owner"] = new Error("initial"); await h.start();
    await h.click("Minimal"); await h.click(review); h.routes["/config/owner"] = value;
    await h.click("Retry check service availability");
    assert.equal(h.button(run).disabled, true); assert.equal(h.button("Minimal")["aria-pressed"], "true");
    assert.match(h.el.textContent, /availability is unknown/); assert.equal(h.posts().length, 0);
  }
});

test("owner retry is deadline and route fenced and shares the mutation lock", async () => {
  for (const departure of ["timeout", "hash", "reenter"]) {
    const h = harness(); h.routes["/config/owner"] = new Error("initial"); await h.start();
    await h.click("Minimal"); await h.click(review);
    const pending = deferred(); h.routes["/config/owner"] = { testBody: pending.promise };
    const retry = h.click("Retry check service availability"); await flush();
    const call = h.calls.at(-1), count = h.calls.length;
    await h.click("Retry check service availability"); await h.click(run); await h.click("Cancel run");
    assert.equal(h.calls.length, count); assert.equal(h.posts().length, 0);
    if (departure === "timeout") { h.advance(3000); await retry; assert.equal(call.signal.aborted, true); }
    if (departure === "hash") h.location.hash = "#diagnostics";
    if (departure === "reenter") { h.leave(); h.routes["/config/owner"] = new Error("new gate"); await h.start(); }
    const before = h.el.textContent;
    pending.resolve({ attached: false, available: false, durable: false }); await retry; await flush();
    assert.equal(h.el.textContent, before); assert.equal(h.button(run).disabled, true);
    assert.equal(h.posts().length, 0); h.leave(); assert.equal(h.timers.size, 0);
  }
});

test("mutation in flight prevents owner gate retry", async () => {
  const h = harness(); await h.start(); await h.click("Minimal"); await h.click(review);
  const pending = deferred(); h.submit(() => pending.promise);
  const start = h.click(run); await flush(); const count = h.calls.length;
  await h.click("Retry check service availability");
  assert.equal(h.calls.length, count); assert.equal(h.posts().length, 1);
  pending.resolve({ status: "running", run_id: 1 }); await start;
});

test("malformed initial report elements never publish verdicts and expose GET retry", async () => {
  for (const patch of [{ planned: ["1"] }, { planned: [null] }, { results: [null] },
    { results: [{ id: 1, pass: true, skipped: false, supported: "yes" }] },
    { results: [{ id: 1, pass: false, skipped: 0, supported: true }] },
    { results: [{ id: 1, pass: true, skipped: false, supported: true, lease_us: -1 }] }]) {
    const h = harness(); h.routes["/check-runs"] = { run_id: 1, status: "running", planned: [], results: [], ...patch };
    await h.start();
    assert.equal(h.publications.length, 0); assert.doesNotMatch(h.el.textContent, /: PASS|: FAIL/);
    assert.ok(h.button("Retry check report")); assert.equal(h.button("Cancel run"), undefined);
    assert.equal(h.calls.some(call => call.route === "/config/owner"), false);
    assert.equal(h.posts().length, 0);
  }
});

test("retry after initial timeout is bounded, single-flight and ignores old late response", async () => {
  const h = harness(), initial = deferred(), retryPending = deferred();
  h.routes["/check-runs"] = initial.promise;
  const first = h.start(); await flush(); h.advance(3000); await first;
  assert.ok(h.button("Retry check report")); assert.equal(h.publications.length, 0);
  h.routes["/check-runs"] = retryPending.promise;
  const retry = h.click("Retry check report"); await flush();
  await h.click("Retry check report");
  assert.equal(h.calls.filter(call => call.route === "/check-runs").length, 2);
  h.advance(3000); await retry; assert.ok(h.button("Retry check report"));
  h.routes["/check-runs"] = { run_id: 2, status: "running", planned: [1],
    results: [{ id: 1, pass: true, skipped: false, supported: true }] };
  await h.click("Retry check report"); assert.equal(h.publications.length, 1);
  assert.match(h.el.textContent, /: PASS/); assert.equal(h.button("Cancel run").disabled, false);
  const before = h.el.textContent;
  initial.resolve({ run_id: 3, status: "running", planned: [], results: [] });
  retryPending.resolve({ run_id: 4, status: "running", planned: [], results: [] });
  await flush(); assert.equal(h.el.textContent, before); assert.equal(h.publications.length, 1);
  assert.equal(h.posts().length, 0);
});

test("retry is fenced on hash departure and preserves earlier uncertainty", async () => {
  const h = harness(); await h.start(); h.submit(async () => new Error("lost"));
  await h.click("Minimal"); await h.click(review); await h.click(run);
  assert.equal(h.posts().length, 1);
  h.routes["/check-runs"] = new Error("offline"); await h.start();
  assert.match(h.el.textContent, /outcome is unconfirmed/);
  const pending = deferred(); h.routes["/check-runs"] = pending.promise;
  const retry = h.click("Retry check report"); await flush(); h.location.hash = "#diagnostics";
  pending.resolve({ run_id: 9, status: "running", planned: [], results: [] }); await retry;
  assert.match(h.el.textContent, /outcome is unconfirmed/);
  assert.equal(h.button("Minimal"), undefined); assert.equal(h.posts().length, 1);
  h.leave(); assert.equal(h.timers.size, 0);
});

test("full owner preflight is bounded for stalled headers and body without dispatch", async () => {
  for (const phase of ["headers", "body"]) {
    const h = harness(); await h.start(); await h.click("Minimal"); await h.click(review);
    const pending = deferred(); h.routes["/config/owner"] = phase === "headers" ? pending.promise : { testBody: pending.promise };
    const action = h.click(run); await flush();
    const call = h.calls.at(-1); h.advance(3000); await action;
    assert.equal(call.signal.aborted, true); assert.equal(h.posts().length, 0);
    assert.match(h.el.textContent, /timed out/);
    const before = h.el.textContent;
    pending.resolve({ attached: false, available: false, durable: false }); await flush();
    assert.equal(h.el.textContent, before); assert.equal(h.posts().length, 0);
    h.leave(); assert.equal(h.timers.size, 0);
  }
});

test("initial owner and report reads time out even when transport ignores abort", async () => {
  for (const endpoint of ["/config/owner", "/check-runs"]) for (const phase of ["headers", "body"]) {
    const h = harness(), pending = deferred();
    h.routes[endpoint] = phase === "headers" ? pending.promise : { testBody: pending.promise };
    const loading = h.start(); await flush(); h.advance(3000); await loading;
    const call = h.calls.find(item => item.route === endpoint); assert.equal(call.signal.aborted, true);
    const before = h.el.textContent;
    pending.resolve(endpoint === "/config/owner" ? { attached: false, available: false, durable: false } :
      { run_id: 1, status: "running", planned: [], results: [] });
    await flush(); assert.equal(h.el.textContent, before); assert.equal(h.posts().length, 0);
    h.leave(); assert.equal(h.timers.size, 0);
  }
});

test("route departure cancels deadline timers and ignores an abort-resistant response", async () => {
  const h = harness(); await h.start();
  const pending = deferred(); h.routes["/check-runs"] = pending.promise;
  const refresh = h.click("Refresh check report"); await flush();
  const call = h.calls.at(-1); h.leave(); await refresh; await flush();
  assert.equal(call.signal.aborted, true); assert.equal(h.timers.size, 0);
  const before = h.el.textContent;
  pending.resolve({ run_id: 1, status: "running", planned: [], results: [] }); await flush();
  assert.equal(h.el.textContent, before); assert.equal(h.posts().length, 0);
});

test("refresh and dispatched actions time out, retain warnings and ignore late headers or body", async () => {
  for (const action of ["refresh", "start", "cancel"]) for (const phase of ["headers", "body"]) {
    const h = harness(); if (action !== "start") h.routes["/check-runs"].status = "running"; await h.start();
    const pending = deferred(); const value = phase === "headers" ? pending.promise : { testBody: pending.promise };
    if (action === "refresh") h.routes["/check-runs"] = value;
    else h.submit(() => value);
    if (action === "start") { await h.click("Minimal"); await h.click(review); }
    const request = h.click(action === "refresh" ? "Refresh check report" : action === "start" ? run : "Cancel run");
    await flush(); const call = h.calls.at(-1); h.advance(3000); await request;
    assert.equal(call.signal.aborted, true); assert.match(h.el.textContent, /report is stale or unavailable/i);
    if (action !== "refresh") assert.match(h.el.textContent, /outcome is unconfirmed/);
    assert.equal(h.button("Cancel run").disabled, true);
    await h.click("Medium"); assert.match(h.el.textContent, /report is stale or unavailable/i);
    const before = h.el.textContent, count = h.calls.length;
    pending.resolve(action === "start" ? { run_id: 4, status: "running" } : action === "cancel" ?
      { status: "cancelled" } : { run_id: 4, status: "running", planned: [], results: [] });
    await flush(); assert.equal(h.el.textContent, before); assert.equal(h.calls.length, count);
    assert.equal(h.posts().length, action === "refresh" ? 0 : 1);
    h.leave(); assert.equal(h.timers.size, 0);
  }
});

test("malformed planned and result entries never qualify cancellation or clear stale marker", async () => {
  const h = harness(); h.routes["/check-runs"].status = "running"; await h.start();
  for (const patch of [{ planned: [null] }, { planned: ["1"] }, { planned: [-1] }, { planned: [4294967296] },
    { planned: Array(33).fill(1) }, { results: [null] }, { results: [{}] },
    { results: [{ id: 1, pass: true, skipped: false, supported: "yes" }] },
    { results: [{ id: 1, pass: true, skipped: false, supported: true, lease_us: -1 }] }]) {
    h.routes["/check-runs"] = { status: "running", run_id: 1, planned: [], results: [], ...patch };
    await h.click("Refresh check report"); assert.equal(h.button("Cancel run").disabled, true);
    await h.click("Minimal"); assert.match(h.el.textContent, /report is stale or unavailable/i);
    await h.click("Cancel run"); assert.equal(h.posts().length, 0);
  }
  h.routes["/check-runs"] = { status: "running", run_id: 1, planned: [6], results: [
    { id: 6, pass: true, skipped: false, supported: true, lease_us: 100 }] };
  await h.click("Refresh check report"); assert.equal(h.button("Cancel run").disabled, false);
  assert.doesNotMatch(h.el.textContent, /report is stale or unavailable/i);
});

test("dispatch uncertainty is immediate and survives failure, draft edits and refresh", async () => {
  for (const action of ["start", "cancel"]) {
    const h = harness(); if (action !== "start") h.routes["/check-runs"].status = "running"; await h.start();
    const pending = deferred(); h.submit(() => pending.promise);
    if (action === "start") { await h.click("Minimal"); await h.click(review); }
    const request = h.click(action === "start" ? run : "Cancel run"); await flush();
    assert.match(h.el.textContent, /outcome is unconfirmed/);
    pending.resolve(new Error("lost")); await request;
    assert.match(h.el.textContent, /outcome is unconfirmed/);
    await h.click("Maximum"); await h.click("Minimal"); await h.click(review);
    assert.match(h.el.textContent, /outcome is unconfirmed/);
    await h.click("Refresh check report");
    assert.match(h.el.textContent, /outcome is unconfirmed/);
    assert.equal(h.posts().length, 1);
  }
});

test("malformed success acknowledgements cannot clear uncertainty", async () => {
  for (const action of ["start", "cancel"]) {
    const h = harness(); if (action !== "start") h.routes["/check-runs"].status = "running"; await h.start();
    h.submit(async () => ({}));
    if (action === "start") { await h.click("Minimal"); await h.click(review); }
    await h.click(action === "start" ? run : "Cancel run");
    assert.match(h.el.textContent, /outcome is unconfirmed/);
    assert.equal(h.button("Cancel run").disabled, true);
    await h.click("Medium"); assert.match(h.el.textContent, /outcome is unconfirmed/);
  }
});

test("cancel requires a recent valid running read after failed, malformed or slow refresh", async () => {
  const h = harness(); h.routes["/check-runs"].status = "running"; await h.start();
  assert.equal(h.button("Cancel run").disabled, false);
  for (const value of [new Error("offline"), { status: "running" },
    { status: "running", run_id: 0, planned: [], results: [] },
    { status: "running", run_id: 1, planned: "bad", results: [] }]) {
    h.routes["/check-runs"] = value; await h.click("Refresh check report");
    assert.equal(h.button("Cancel run").disabled, true);
    await h.click("Cancel run"); assert.equal(h.posts().length, 0);
  }
  const pending = deferred(); h.routes["/check-runs"] = pending.promise;
  const refresh = h.click("Refresh check report"); await flush();
  await h.click("Cancel run"); assert.equal(h.posts().length, 0);
  h.advance(6000); pending.resolve({ status: "running", run_id: 2, planned: [], results: [] }); await refresh;
  assert.equal(h.button("Cancel run").disabled, true);
  await h.click("Cancel run"); assert.equal(h.posts().length, 0);
  h.routes["/check-runs"] = { status: "running", run_id: 2, planned: [], results: [] };
  await h.click("Refresh check report"); assert.equal(h.button("Cancel run").disabled, false);
  h.advance(6000); assert.equal(h.button("Cancel run").disabled, true);
  await h.click("Cancel run"); assert.equal(h.posts().length, 0);
});

test("owner recheck cannot dispatch after hash departure or a new visit", async () => {
  for (const departure of ["hash", "leave", "reenter"]) {
    const h = harness(); await h.start(); await h.click("Minimal"); await h.click(review);
    const pending = deferred(); h.routes["/config/owner"] = pending.promise;
    const start = h.click(run); await flush();
    if (departure === "hash") h.location.hash = "#diagnostics";
    else { h.leave(); if (departure === "reenter") { h.routes["/config/owner"] = { attached: false, available: false, durable: false }; await h.start(); } }
    pending.resolve({ attached: false, available: false, durable: false }); await start;
    assert.equal(h.posts().length, 0, departure);
  }
});

test("late start and cancel completion cannot reload or publish into a later visit", async () => {
  for (const action of ["start", "cancel"]) for (const outcome of ["success", "error"]) {
    const h = harness(); if (action !== "start") h.routes["/check-runs"].status = "running"; await h.start();
    const pending = deferred(); h.submit(() => pending.promise);
    if (action === "start") { await h.click("Minimal"); await h.click(review); }
    const request = h.click(action === "start" ? run : "Cancel run"); await flush();
    assert.equal(h.posts().length, 1);
    h.leave(); await h.start();
    await h.click("Medium");
    const before = h.el.textContent, count = h.calls.length;
    assert.match(before, /outcome is unconfirmed/);
    pending.resolve(outcome === "success" ? { status: "idle" } : new Error("late failure"));
    await request; await flush();
    assert.equal(h.calls.length, count); assert.equal(h.el.textContent, before);
    assert.equal(h.posts().length, 1);
  }
});

test("explicit refresh reads active report without resetting draft or dispatching actions", async () => {
  const h = harness(); await h.start(); await h.click("Medium"); await h.click(review);
  h.routes["/check-runs"] = { run_id: 2, status: "running", planned: [], results: [] };
  await h.click("Refresh check report");
  assert.match(h.el.textContent, /running/); assert.equal(h.button("Cancel run").disabled, false);
  assert.equal(h.button(run).disabled, true); assert.equal(h.posts().length, 0);
  const pending = deferred(); h.routes["/check-runs"] = pending.promise;
  const refresh = h.click("Refresh check report"); await flush();
  h.location.hash = "#diagnostics"; pending.resolve({ status: "late" }); await refresh;
  assert.doesNotMatch(h.el.textContent, /late/); assert.equal(h.posts().length, 0);
});

test("departure aborts pending reads and prevents follow-up or stale publication", async () => {
  let resolve;
  const pending = new Promise(done => { resolve = done; });
  const h = harness(); h.routes["/check-runs"] = pending;
  const loading = h.start();
  await Promise.resolve(); await Promise.resolve();
  const link = h.all().find(node => node.tag === "a");
  assert.equal(link.href, "#diagnostics");
  assert.equal(link.textContent, "Return to Diagnostics");
  const request = h.calls.find(call => call.route === "/check-runs");
  h.leave(); assert.equal(request.signal.aborted, true);
  resolve({ status: "idle", planned: [], results: [] }); await loading;
  assert.equal(h.calls.some(call => call.route === "/config/owner"), false);
  assert.equal(h.button("Minimal"), undefined);
  assert.equal(h.posts().length, 0);
});

test("presets only select drafts; reviewed nonhydraulic scope is submitted exactly once", async () => {
  const h = harness(); await h.start();
  assert.equal(h.button(run).disabled, true);
  for (const name of ["Minimal", "Medium", "Maximum"]) {
    await h.click(name); assert.equal(h.posts().length, 0);
    assert.equal(h.button(run).disabled, true);
  }
  await h.click("Medium"); await h.click(run); assert.equal(h.posts().length, 0);
  await h.click(review);
  assert.match(h.el.textContent, /Reviewed scope: Electronics & power/);
  await h.click(run);
  assert.deepEqual(JSON.parse(h.posts()[0].body), { checks: [1, 2, 3, 4, 5] });
  assert.equal(h.posts().length, 1); assert.equal(h.button(run).disabled, true);
});

test("hydraulics require fresh opt-in for review but unsupported execution always stays blocked", async () => {
  const h = harness(); await h.start(); await h.click("Maximum");
  assert.equal(h.consent().checked, false); assert.equal(h.button(review).disabled, true);
  await h.click(review); await h.click(run); assert.equal(h.posts().length, 0);
  h.consent().checked = true; h.consent().listeners.change(); await h.click(review);
  assert.equal(h.button(run).disabled, true); await h.click(run); assert.equal(h.posts().length, 0);
  assert.match(h.el.textContent, /scoped authorization, water\/runtime bounds/);
  await h.click("Maximum"); assert.equal(h.consent().checked, false);
  await h.click("Minimal"); await h.click(review);
  await h.click("Maximum"); await h.click(run); assert.equal(h.posts().length, 0);
});

test("owner, unknown and failed service gates fail closed without legacy POST fallback", async () => {
  for (const owner of [{ available: true, durable: true }, { available: false, durable: true }, {},
    { available: false, durable: false },
    { attached: true, available: false, durable: false },
    { attached: null, available: false, durable: false },
    { attached: 0, available: false, durable: false },
    { attached: "false", available: false, durable: false },
    { attached: false, available: true, durable: false },
    { attached: false, available: false, durable: true },
    { attached: false, available: 0, durable: false }, new Error("owner offline")]) {
    const h = harness(); h.routes["/config/owner"] = owner; await h.start();
    await h.click("Minimal"); await h.click(review); await h.click(run);
    assert.equal(h.button(run).disabled, true); assert.equal(h.posts().length, 0);
    assert.match(h.el.textContent, /availability is unknown/);
    if (owner instanceof Error) assert.match(h.el.textContent, /owner offline/);
  }
});

test("service ownership is checked again after review and gates are not bypassed", async () => {
  for (const owner of [{ attached: true, available: true, durable: true },
    { attached: true, available: false, durable: false }, { available: false, durable: false }]) {
    const h = harness(); await h.start(); await h.click("Minimal"); await h.click(review);
    assert.equal(h.button(run).disabled, false);
    h.routes["/config/owner"] = owner; await h.click(run);
    assert.equal(h.posts().length, 0); assert.match(h.el.textContent, /unavailable in owner mode/);
    assert.equal(h.button(run).disabled, true);
  }
});

test("busy, HTTP and transport errors are visible, consume review and never auto-retry", async () => {
  for (const response of [{ httpStatus: 409, error: "busy" }, { httpStatus: 503, error: "unsupported" }, new Error("disconnected")]) {
    const h = harness(); h.submit(async () => response); await h.start();
    await h.click("Minimal"); await h.click(review); await h.click(run);
    assert.match(h.el.textContent, /busy|unsupported|disconnected/);
    assert.match(h.el.textContent, /request may have reached the service/);
    assert.equal(h.button(run).disabled, true); await h.click(run); assert.equal(h.posts().length, 1);
  }
});

test("in-flight start prevents duplicate dispatch and draft changes", async () => {
  let finish;
  const pending = new Promise(resolve => { finish = resolve; });
  const h = harness(); h.submit(() => pending); await h.start();
  await h.click("Minimal"); await h.click(review);
  const first = h.click(run); await Promise.resolve(); await Promise.resolve();
  await h.click(run); await h.click("Maximum");
  assert.equal(h.button("Maximum").disabled, true);
  finish({ status: "running" }); await first;
  assert.equal(h.posts().length, 1); assert.deepEqual(JSON.parse(h.posts()[0].body).checks, [1, 2]);
});

test("run read failure and cancellation errors are rendered in-page", async () => {
  const bad = harness(); bad.routes["/check-runs"] = new Error("check read failed"); await bad.start();
  assert.match(bad.el.textContent, /check read failed/); assert.equal(bad.posts().length, 0);
  const h = harness(); h.routes["/check-runs"].status = "running";
  h.submit(async () => ({ httpStatus: 409, error: "cancel rejected" })); await h.start();
  await h.click("Cancel run"); assert.match(h.el.textContent, /cancel rejected/);
  assert.equal(h.posts()[0].route, "/check-runs/cancel");
});

const inventory = devices => ({ devices, found: {
  pc: devices.filter(device => device.id === "pc").length,
  vc: devices.filter(device => device.id === "vc").length,
} });

test("Status foundation uses only source-backed identities in PC/WC/VC order and never infers health", async () => {
  const h = harness();
  h.routes["/devices"] = inventory([
    { id: "vc", serial: "VC-old", online: false },
    { id: "pc", serial: "PC-one", online: true },
  ]);
  await h.start();
  const text = h.el.textContent;
  assert.ok(text.indexOf("On time") < text.indexOf("Water tank"));
  assert.ok(text.indexOf("Water tank") < text.indexOf("Accumulator / power"));
  assert.ok(text.indexOf("PC serial PC-one") < text.indexOf("Identity unavailable"));
  assert.ok(text.indexOf("Identity unavailable") < text.indexOf("VC serial VC-old"));
  assert.match(text, /VC serial VC-old: health UNK/);
  assert.match(text, /PC serial PC-one: health UNK/);
  assert.doesNotMatch(text, /health (OK|FAIL|WRN)|\bONLINE\b|\bOFFLINE\b|\d+%/);
  assert.equal(h.all().find(node => node.tag === "a").href, "#diagnostics");
  assert.deepEqual(h.calls.map(call => call.route).sort(), ["/check-runs", "/config/owner", "/devices"]);
  assert.equal(h.posts().length, 0);
});

test("fallback, failed and malformed inventory stay unavailable rather than empty or healthy", async () => {
  for (const devices of [null, {}, new Error("offline"),
    { devices: [{ id: "pc", online: true }] },
    { found: { pc: 0, vc: 0 }, devices: [{ id: "pc", serial: "bad", online: true }] },
    inventory([{ id: "pc", serial: "", online: true }]),
    inventory([{ id: "pc", serial: "bad", online: "true" }]),
    inventory([{ id: "psu", serial: "bad", online: true }]),
    inventory([{ id: "pc", serial: "duplicate", online: true }, { id: "pc", serial: "duplicate", online: false }]),
  ]) {
    const h = harness(); h.routes["/devices"] = devices; await h.start();
    assert.match(h.el.textContent, /Inventory unavailable; health UNK/);
    assert.doesNotMatch(h.el.textContent, /No PC reported|serial bad|serial duplicate/);
    assert.ok(h.button(review)); assert.equal(h.posts().length, 0);
  }
});

test("valid empty inventory differs from unavailable; check failures do not hide Status", async () => {
  const h = harness(); h.routes["/devices"] = inventory([]);
  h.routes["/check-runs"] = new Error("checks unavailable"); await h.start();
  assert.match(h.el.textContent, /No PC reported in this inventory snapshot/);
  assert.match(h.el.textContent, /No VC reported in this inventory snapshot/);
  assert.match(h.el.textContent, /checks unavailable/);
  assert.match(h.el.textContent, /Qualified level, volume and forecast source unavailable/);
  assert.equal(h.posts().length, 0);
});

test("reload replaces device identities without retaining prior health or merging replacements", async () => {
  const h = harness(); h.routes["/devices"] = inventory([{ id: "pc", serial: "old", online: true }]);
  await h.start();
  h.routes["/devices"] = inventory([{ id: "pc", serial: "new", online: true }]); await h.start();
  assert.match(h.el.textContent, /PC serial new: health UNK/);
  assert.doesNotMatch(h.el.textContent, /PC serial old/);
  h.routes["/devices"] = new Error("lost"); await h.start();
  assert.doesNotMatch(h.el.textContent, /PC serial new/);
  assert.match(h.el.textContent, /Inventory unavailable/);
});

test("late loads cannot overwrite a newer Status or check-service gate", async () => {
  const h = harness(); let finishDevices, finishChecks;
  h.routes["/devices"] = () => new Promise(resolve => { finishDevices = resolve; });
  h.routes["/check-runs"] = () => new Promise(resolve => { finishChecks = resolve; });
  const first = h.start();
  h.routes["/devices"] = inventory([{ id: "vc", serial: "current", online: true }]);
  h.routes["/check-runs"] = { run_id: 0, status: "idle", planned: [], results: [] };
  h.routes["/config/owner"] = { attached: true, available: true, durable: true };
  await h.start();
  finishDevices(inventory([{ id: "pc", serial: "late", online: true }]));
  finishChecks({ status: "running", planned: [], results: [] }); await first;
  assert.match(h.el.textContent, /VC serial current/); assert.doesNotMatch(h.el.textContent, /PC serial late/);
  assert.equal(h.button("Cancel run").disabled, true);
  await h.click("Minimal"); await h.click(review); await h.click(run);
  assert.equal(h.posts().length, 0);
});

test("check outcomes keep skipped, unsupported and unknown distinct from FAIL", async () => {
  const h = harness();
  h.routes["/check-runs"] = { run_id: 7, status: "complete", planned: [1, 2, 3, 4],
    results: [{ id: 1, pass: true, supported: true },
      { id: 2, pass: false, supported: true },
      { id: 3, pass: false, skipped: true, supported: true },
      { id: 4, pass: false, supported: false }] };
  h.renderReport(h.routes["/check-runs"]);
  assert.match(h.el.textContent, /: PASS/);
  assert.match(h.el.textContent, /: FAIL/);
  assert.match(h.el.textContent, /: SKIPPED/);
  assert.match(h.el.textContent, /: UNSUPPORTED/);
  assert.doesNotMatch(h.el.textContent, /FAIL \(skipped\)/);
  assert.doesNotMatch(h.el.textContent, /FAIL \(unsupported\)/);
});

test("typed check evidence renders the stable id/name and supplied source, severity and reason code", async () => {
  const h = harness();
  h.routes["/check-runs"] = { run_id: 9, status: "complete", planned: [1],
    results: [{ id: 1, name: "Power rail", pass: true, supported: true,
      source: "owner", severity: "warning", reason_code: "vc_rail_low" }] };
  h.renderReport(h.routes["/check-runs"]);
  const text = h.el.textContent;
  assert.match(text, /Power rail \(ID 1\): PASS/);
  assert.match(text, /ID=1/);
  assert.match(text, /Source=owner/);
  assert.match(text, /Severity=warning/);
  assert.match(text, /Reason=vc_rail_low/);
});

test("observed/updated time and age render only from supplied evidence", async () => {
  const h = harness();
  h.routes["/check-runs"] = { run_id: 10, status: "complete", planned: [1, 2, 3],
    results: [
      { id: 1, pass: true, supported: true, observed_at_us: "1700000000000000", age_us: "2500000" },
      { id: 2, pass: true, supported: true },
      { id: 3, pass: true, supported: true, updated_at_ms: 1700000000000 },
    ] };
  h.renderReport(h.routes["/check-runs"]);
  const text = h.el.textContent;
  assert.match(text, /Observed=1700000000000000 us/);
  assert.match(text, /Age=2500000 us/);
  assert.match(text, /Observed=unknown/);
  assert.match(text, /Age=unavailable/);
  assert.match(text, /Updated=1700000000000 ms/);
  assert.doesNotMatch(text, /Observed=(0|2500000)/);
});

test("invalid timestamps and ages stay unknown and are never substituted with local time", async () => {
  const h = harness();
  h.routes["/check-runs"] = { run_id: 11, status: "complete", planned: [1, 2, 3],
    results: [
      { id: 1, pass: true, supported: true, observed_at_us: -5, age_us: -1 },
      { id: 2, pass: true, supported: true, observed_at_us: "not-a-date", age_us: "NaN" },
      { id: 3, pass: true, supported: true, observed_at_us: NaN, age_us: Infinity, updated_at: null },
    ] };
  h.renderReport(h.routes["/check-runs"]);
  const text = h.el.textContent;
  assert.match(text, /Observed=unknown/);
  assert.match(text, /Age=unknown/);
  assert.match(text, /Updated=unknown/);
  assert.doesNotMatch(text, /Observed=-5/);
  assert.doesNotMatch(text, /not-a-date/);
  assert.doesNotMatch(text, /Infinity/);
});

test("unrecognized typed outcomes stay UNKNOWN rather than falling through to PASS", async () => {
  const h = harness();
  h.routes["/check-runs"] = { run_id: 12, status: "complete", planned: [1, 2],
    results: [
      { id: 1, pass: true, supported: true, outcome: "maybe" },
      { id: 2, pass: true, supported: true, outcome: 1 },
    ] };
  h.renderReport(h.routes["/check-runs"]);
  const text = h.el.textContent;
  assert.match(text, /Electronics & power: UNKNOWN/);
  assert.doesNotMatch(text, /Electronics & power: PASS/);
  assert.match(text, /Configuration: UNKNOWN/);
});

test("uptime is never used as observed freshness evidence", async () => {
  const h = harness();
  h.routes["/check-runs"] = { run_id: 13, status: "complete", planned: [1],
    results: [{ id: 1, pass: true, supported: true, uptime_us: 987654321, uptime: 42 }] };
  h.renderReport(h.routes["/check-runs"]);
  const text = h.el.textContent;
  assert.match(text, /Observed=unknown/);
  assert.doesNotMatch(text, /987654321/);
  assert.doesNotMatch(text, /Observed=42/);
});

test("bounded execution evidence stays distinct from unsupported capability", async () => {
  const h = harness();
  h.routes["/check-runs"] = { run_id: 14, status: "complete", planned: [1, 2],
    results: [
      { id: 1, pass: true, supported: true, poll_cycle_us: 100, lease_us: 200, utilization_permille: 5 },
      { id: 2, pass: false, supported: false, poll_cycle_us: 100 },
    ] };
  h.renderReport(h.routes["/check-runs"]);
  const text = h.el.textContent;
  assert.match(text, /bounded execution/);
  assert.match(text, /: UNSUPPORTED/);
  assert.equal((text.match(/bounded execution/g) || []).length, 1);
});

test("a typed outcome that contradicts the boolean verdict stays UNKNOWN", async () => {
  const h = harness();
  h.routes["/check-runs"] = { run_id: 15, status: "complete", planned: [1, 2],
    results: [
      { id: 1, pass: false, supported: true, outcome: "PASS" },
      { id: 2, pass: true, supported: true, outcome: "FAIL" },
    ] };
  h.renderReport(h.routes["/check-runs"]);
  const text = h.el.textContent;
  assert.doesNotMatch(text, /Electronics & power: PASS/);
  assert.doesNotMatch(text, /Configuration: FAIL/);
  assert.match(text, /: UNKNOWN/);
});

test("an ISO observed timestamp is rendered verbatim without a unit suffix", async () => {
  const h = harness();
  h.routes["/check-runs"] = { run_id: 16, status: "complete", planned: [1],
    results: [{ id: 1, pass: true, supported: true, observed_at: "2026-12-06T18:00:00Z" }] };
  h.renderReport(h.routes["/check-runs"]);
  assert.match(h.el.textContent, /Observed=2026-12-06T18:00:00Z/);
  assert.doesNotMatch(h.el.textContent, /2026-12-06T18:00:00Z (us|ms)/);
});
