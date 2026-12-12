const { test } = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");

const topology = (revision = "0000000000000000") =>
  ({ revision, physical_sim: true, wc: { datetime: {}, schedule: {}, faults: {} }, pcs: [] });
const response = (data = topology()) => ({ ok: true, json: async () => data });
function deferred() {
  let resolve, reject;
  const promise = new Promise((yes, no) => { resolve = yes; reject = no; });
  return { promise, resolve, reject };
}

function harness() {
  let now = 0;
  const calls = [], timers = new Map(), elements = new Map();
  const ids = ["status-line", "properties", "t-physical", "t-save", "t-load", "c-pause", "c-resume",
    "c-step", "c-reset", "c-speed", "c-speed-x1", "c-speed-x2", "c-speed-x10", "c-speed-x20"];
  for (const id of ids) elements.set(id, {
    disabled: false, textContent: "", value: "1", contains: () => false,
    addEventListener(event, callback) { this[event] = callback; },
  });
  const constrained = { disabled: true };
  const editable = { disabled: false };
  const controls = [...elements.entries()].filter(([id]) => !["status-line", "properties"].includes(id))
    .map(([, el]) => el).concat(constrained, editable);
  let nextTimer = 0, renders = 0;
  const context = vm.createContext({
    document: { getElementById: id => elements.get(id), querySelectorAll: () => controls, activeElement: null },
    performance: { now: () => now }, AbortController,
    setTimeout: callback => { timers.set(++nextTimer, callback); return nextTimer; },
    clearTimeout: id => timers.delete(id), setInterval: () => {},
    console: { error: () => {} },
    fetch: (url, options) => { calls.push({ url, options }); return h.fetch(url, options); },
    renderTree: () => {}, renderProperties: () => { ++renders; }, bootScenarioJobs: () => {},
  });
  const run = code => vm.runInContext(code, context);
  for (const file of ["api.js", "app.js"]) {
    const source = fs.readFileSync(path.join(__dirname, "..", "js", file), "utf8");
    run(file === "app.js" ? source.replace(/^boot\(\);$/m, "") : source);
  }
  const h = { context, run, calls, elements, constrained, editable, timers,
    fetch: async () => response(), advance: ms => { now += ms; }, renders: () => renders,
    posts: () => calls.filter(call => call.options.method === "POST"),
  };
  return h;
}

test("startup, failed reads and expired snapshots reject mutations without sending", async () => {
  const h = harness();
  h.run("syncFixtureControls()");
  assert.equal(h.editable.disabled, true);
  await assert.rejects(h.run('postJson("/topology/wc", {})'), /action not sent/);
  await h.run("poll()");
  assert.equal(h.editable.disabled, false);
  assert.equal(h.constrained.disabled, true, "intrinsic tree limits survive connection gating");
  h.advance(3500);
  await assert.rejects(h.run('postJson("/topology/wc", {})'), /stale/);
  assert.equal(h.editable.disabled, true);
  await h.run("poll()");
  h.fetch = async () => { throw new Error("offline"); };
  await h.run("poll()");
  await assert.rejects(h.run('postJson("/topology/vc/add", {})'), /action not sent/);
  assert.equal(h.posts().length, 0);
  assert.match(h.elements.get("status-line").textContent, /fixture actions disabled/);
});

test("one deliberate mutation requires post-attempt readback; concurrent actions are not queued", async () => {
  const h = harness();
  await h.run("poll()");
  const pending = deferred();
  h.fetch = () => pending.promise;
  const mutation = h.run('postJson("/topology/line", { pc: 7, line: 3, fault_break: true })');
  assert.equal(h.editable.disabled, true);
  await assert.rejects(h.run('postJson("/control", { action: "reset" })'), /action not sent/);
  await h.run("poll()");
  assert.equal(h.calls.length, 2, "polling skips the in-flight write");
  pending.resolve(response({ ok: true }));
  await mutation;
  await assert.rejects(h.run('postJson("/topology/save", {})'), /action not sent/);
  h.fetch = async () => response();
  await h.run("poll()");
  assert.equal(h.run("fixtureWritable()"), true);
  assert.equal(h.posts().length, 1, "readback never replays a mutation");
  assert.equal(h.posts()[0].options.body, '{"pc":7,"line":3,"fault_break":true}');
  assert.match(h.elements.get("status-line").textContent, /not product acceptance/);
});

test("pre-mutation reads cannot reauthorize actions, even when refresh joins them", async () => {
  const h = harness();
  await h.run("poll()");
  const old = deferred();
  h.fetch = () => old.promise;
  const oldRead = h.run("poll()");
  h.fetch = async () => response({ ok: true });
  await h.run('postJson("/topology/load", {})');
  const readback = h.run("refresh()");
  assert.equal(readback, oldRead, "refresh joins rather than overlaps the pre-mutation read");
  old.resolve(response());
  await readback;
  assert.equal(h.run("fixtureWritable()"), false);
  h.fetch = async () => response();
  await h.run("poll()");
  assert.equal(h.run("fixtureWritable()"), true, "only a new post-mutation read restores readiness");
});

test("concurrent failed reads share one request and release the single-flight guard", async () => {
  const h = harness();
  await h.run("poll()");
  const first = deferred();
  h.fetch = () => first.promise;
  const firstRead = h.run("poll()");
  assert.equal(h.run("poll()"), firstRead);
  assert.equal(h.calls.length, 2);
  first.reject(new Error("disconnected"));
  await firstRead;
  assert.equal(h.run("fixtureWritable()"), false);
  h.fetch = async () => response();
  await h.run("poll()");
  assert.equal(h.run("fixtureWritable()"), true);
});

for (const latency of [1500, 2500]) {
  test(`sustained ${latency}ms topology latency accepts replies despite one-second poll ticks`, async () => {
    const h = harness();
    let active = 0, maxActive = 0;
    for (let cycle = 0; cycle < 6; ++cycle) {
      const pending = deferred();
      h.fetch = () => {
        maxActive = Math.max(maxActive, ++active);
        return pending.promise.finally(() => { --active; });
      };
      const read = h.run("poll()");
      for (let elapsed = 1000; elapsed < latency; elapsed += 1000) {
        h.advance(1000);
        assert.equal(h.run("poll()"), read, "timer ticks join the active read");
        assert.equal(h.calls.length, cycle + 1, "no overlapping topology fetch");
      }
      h.advance(latency % 1000);
      const snapshot = { ...topology(), sample: cycle };
      pending.resolve(response(snapshot));
      await read;
      assert.equal(h.run("store.topology.sample"), cycle, "each slow success is accepted");
      assert.equal(h.run("fixtureWritable()"), true);
      assert.equal(h.editable.disabled, false);
    }
    assert.equal(maxActive, 1);
    assert.equal(h.timers.size, 0);
    assert.equal(h.posts().length, 0);
  });
}

test("refresh joining an active poll still forces property readback while editing", async () => {
  const h = harness();
  await h.run("poll()");
  h.context.document.activeElement = {};
  h.elements.get("properties").contains = () => true;
  const pending = deferred();
  h.fetch = () => pending.promise;
  const before = h.renders();
  const read = h.run("poll()");
  assert.equal(h.run("refresh()"), read);
  pending.resolve(response());
  await read;
  assert.equal(h.renders(), before + 1);
});

test("malformed topology and a hung read fail closed without losing the last snapshot", async () => {
  const h = harness();
  await h.run("poll()");
  const snapshot = h.run("store.topology");
  for (const data of [null, {}, { ...topology(), pcs: [{ lines: null }] }]) {
    h.fetch = async () => response(data);
    await h.run("poll()");
    assert.equal(h.run("fixtureWritable()"), false);
    assert.equal(h.run("store.topology"), snapshot);
  }
  h.fetch = async () => response();
  await h.run("poll()");
  h.fetch = (url, options) => new Promise((resolve, reject) => {
    assert.equal(options.cache, "no-store");
    options.signal.addEventListener("abort", () => reject(new Error("read timed out")));
  });
  const read = h.run("poll()");
  for (const callback of [...h.timers.values()]) callback();
  await read;
  assert.equal(h.run("fixtureWritable()"), false);
  assert.equal(h.editable.disabled, true);
  assert.equal(h.posts().length, 0);
});

for (const failure of ["network", "http", "json", "timeout"]) {
  test(`ambiguous ${failure} mutation is not replayed after recovery`, async () => {
    const h = harness();
    await h.run("poll()");
    h.fetch = async (url, options) => {
      if (failure === "network") throw new Error("connection lost");
      if (failure === "http") return { ok: false, status: 409 };
      if (failure === "json") return { ok: true, json: async () => { throw new Error("invalid JSON"); } };
      return new Promise((resolve, reject) => options.signal.addEventListener("abort", () => reject(new Error("aborted"))));
    };
    const mutation = h.run('postJson("/topology/vc/remove", { pc: 7, line: 3, vc: 1 })');
    if (failure === "timeout") for (const callback of [...h.timers.values()]) callback();
    await assert.rejects(mutation);
    assert.equal(h.run("fixtureWritable()"), false);
    const before = h.renders();
    h.context.document.activeElement = {};
    h.elements.get("properties").contains = () => true;
    h.fetch = async () => response();
    await h.run("poll()");
    assert.ok(h.renders() > before, "recovery replaces drafts even when a property had focus");
    assert.equal(h.posts().length, 1);
    assert.match(h.elements.get("status-line").textContent, /outcome may be unknown.*no automatic replay/);
    assert.equal(h.timers.size, 0, "deadlines are cleared");
  });
}

test("all live simulator mutation routes share the gate, independently of isolated jobs", async () => {
  const h = harness();
  for (const file of ["properties.js", "tree.js"]) {
    h.run(fs.readFileSync(path.join(__dirname, "..", "js", file), "utf8"));
  }
  // Avoid DOM rendering here; exercise the real property/tree command handlers.
  h.run("renderProperties = () => {}; renderTree = () => {};");
  h.fetch = async url => response(url.endsWith("/engine") ? { now_us: 0 } : topology());
  h.run("boot()");
  await h.run("refresh()");
  h.run("invalidateFixture()");
  await h.run('mutate("/topology/wc", { tank_water_ml: 900 })');
  await h.run("addVc(7, 3)");
  await h.run("removeVc(7, 3, 1)");
  for (const id of ["c-pause", "c-resume", "c-step", "c-reset", "c-speed-x1", "c-speed-x2", "c-speed-x10", "c-speed-x20", "t-save", "t-load"]) {
    await h.elements.get(id).onclick();
  }
  await h.elements.get("c-speed").change();
  await h.elements.get("t-physical").change();
  assert.equal(h.posts().length, 0, "even direct handler calls cannot bypass the gate");
});
