const { test } = require("node:test");
const assert = require("node:assert/strict");
const vm = require("node:vm");
const fs = require("node:fs");
const path = require("node:path");
const { webcrypto } = require("node:crypto");

// Small DOM test double: exercise the shipped classic scripts without a browser dependency.
class Element {
  constructor(tag) { this.tag = tag; this.children = []; this.listeners = {}; this.value = ""; this.style = {}; }
  appendChild(child) { child.parentNode = this; this.children.push(child); return child; }
  remove() { if (this.parentNode) this.parentNode.children = this.parentNode.children.filter(child => child !== this); }
  setAttribute(name, value) { this[name] = value; }
  removeAttribute(name) { delete this[name]; }
  addEventListener(name, fn) { this.listeners[name] = fn; }
  set textContent(value) { this.ownText = value; this.children = []; }
  get textContent() { return this.ownText || ""; }
  set innerHTML(value) { this.children = []; }
  get innerHTML() { return ""; }
}

const key = "watering.owner.intent.v1";
const authorityId = "a".repeat(32);
const recurrence = { kind: 1, weekday_mask: 0, n_days: 0, day_of_month: 0, anchor_epoch: "0",
  hour: 8, minute: 30, window_minutes: 60 };
const moisture = { daily_cap_ul: "1000000", campaign_cap_ul: "500000", dry_threshold_permille: 300,
  wet_threshold_permille: 600, soak_minutes: 30, max_sample_age_us: "60000000", sensor_warmup_us: "1000000", max_campaign_doses: 3 };
const zone = { id: "1", pc_serial: 2147483649, vc_serial: 1, soil_serial: 1, outlet: 0,
  plant_count: 4, network: 2, policy: 1, basis: 1, dose_ul: "50000", volume_limit_ul: "1000000",
  max_runtime_us: "60000000", recurrence };
const operation = (patch = {}) => ({ id: "19", zone_id: "1", phase: 2, outcome: 0,
  authority: authorityId, client_key: "1".repeat(32), effective_revision: "7",
  requested_ul: "200000", common_meter_ul: null, uncertain_ul: null, ...patch });
const readinessView = (selected = "", patch = {}) => ({ readable: true, observed_at_us: "1000000",
  effective_revision: "7", eligibility_complete: false, admission_eligible: false, global_ready: false,
  reasons: [], selected_zone: selected ? { zone_id: selected, reasons: [] } : null, ...patch });
const flush = async () => { for (let i = 0; i < 30; ++i) await Promise.resolve(); };

async function harness({ storage = new Map(), handler, blockedStorage = false, liveBase } = {}) {
  const root = new Element("div"), calls = [], responses = [], timers = [];
  const queueMounts = { mounted: 0, disposed: 0 };
  let now = 1000, readinessSample = 1000000;
  const context = vm.createContext({
    console, Uint8Array, crypto: webcrypto, AbortController, Blob, URL, TextDecoder, TextEncoder,
    performance: liveBase ? performance : { now: () => now },
    document: { createElement: tag => new Element(tag), getElementById: () => root, hidden: false,
      addEventListener: () => {}, removeEventListener: () => {} },
    renderOwnerQueue: () => { ++queueMounts.mounted; return () => { ++queueMounts.disposed; }; },
    state: { snapshot: { source: "owner" } }, snapshotFresh: () => true,
    setState: () => {}, renderWateringMode: () => {}, renderSchedule: () => {},
    renderZoneConfig: () => {}, renderLaneControl: () => {},
    subscribe: () => () => {},
    localStorage: {
      getItem: k => storage.get(k) || null,
      setItem: (k, value) => { if (blockedStorage) throw new Error("storage blocked"); storage.set(k, value); },
      removeItem: k => storage.delete(k),
    },
    setTimeout: (fn, delay) => {
      if (liveBase) { const timer = setTimeout(fn, delay); timer.unref(); return timer; }
      const timer = { fn, delay, at: now + delay, active: true }; timers.push(timer); return timer;
    },
    clearTimeout: timer => { if (liveBase) clearTimeout(timer); else if (timer) timer.active = false; },
    fetch: async (url, options = {}) => {
      const call = { path: url.replace("/api/v1", ""), body: options.body && JSON.parse(options.body) };
      calls.push(call);
      if (liveBase) {
        const timeout = AbortSignal.timeout(5000);
        const response = await fetch(liveBase + url, { ...options,
          signal: options.signal ? AbortSignal.any([options.signal, timeout]) : timeout });
        responses.push({ ...call, status: response.status, result: await response.clone().json() });
        return response;
      }
      const custom = handler && await handler(call, storage, options);
      if (custom instanceof Response) return custom;
      const retained = storage.get(key);
      let body = call.body;
      try { body ||= retained && JSON.parse(retained).body; } catch { /* Corrupt browser storage is not a server failure. */ }
      const bound = { authority: authorityId, client_key: body?.idempotency_key || "1".repeat(32),
        zone_id: body?.zone_id || "1", effective_revision: body?.expected_revision || "7" };
      const result = custom || (call.path === "/config/owner" ? { available: true, ready: true, durable: true, revision: "7" } :
        call.path === "/operations/authority" ? { identity: authorityId } :
        call.path.startsWith("/control/readiness") ? readinessView(new URL("http://wc" + call.path).searchParams.get("zone_id"),
          { observed_at_us: String(++readinessSample) }) :
        call.path.startsWith("/config/owner/zones?") ? { revision: "7", zones: [zone], next_offset: null } :
        call.path.startsWith("/operations?id=") ? operation({ ...bound, id: call.path.split("=")[1] }) :
        call.path === "/operations/start" ? operation(bound) : { completion: "pending", effective_revision: "7" });
      return { ok: !result.httpStatus, status: result.httpStatus || 200, json: async () => result };
    },
    report: e => { throw e; },
  });
  for (const file of ["i18n.js", "api.js", ...(liveBase ? ["components/owner-queue.js"] : []), "sections/watering.js"]) {
    vm.runInContext(fs.readFileSync(path.join(__dirname, "..", "js", file), "utf8"), context, { filename: file });
  }
  await vm.runInContext("loadWatering()", context);
  await flush();
  const all = () => {
    const nodes = [];
    const visit = n => { nodes.push(n); n.children.forEach(visit); };
    visit(root); return nodes;
  };
  const button = name => all().find(n => n.tag === "button" && n.textContent === name);
  const input = label => all().find(n => n["aria-label"] === label);
  const click = async name => { await flush(); const b = button(name); assert.ok(b, name); assert.ok(!b.disabled, name + " disabled"); b.listeners.click(); await flush(); };
  const select = () => { input("Commissioned zone").value = "1"; input("Commissioned zone").listeners.change(); };
  const advance = async ms => {
    now += ms;
    for (const timer of [...timers]) if (timer.active && timer.at <= now) { timer.active = false; timer.fn(); }
    await flush();
  };
  return { context, root, calls, responses, storage, all, button, input, click, select, timers, advance, queueMounts,
    text: () => all().map(node => node.textContent).join("\n") };
}

test("persists exact START before send and retries it after lost response and reload", async () => {
  let attempts = 0, storedBefore;
  const storage = new Map();
  const handler = (call, map) => {
    if (call.path === "/operations/start") {
      storedBefore = JSON.parse(map.get(key)).body;
      assert.equal(JSON.parse(map.get(key)).authority, authorityId);
      assert.deepEqual(storedBefore, call.body);
      if (++attempts === 1) throw new Error("lost response");
    }
  };
  const first = await harness({ storage, handler }); first.select();
  await first.click("Start now");
  assert.equal(attempts, 1);
  assert.match(storedBefore.idempotency_key, /^[a-f0-9]{32}$/);
  assert.equal(storedBefore.expected_revision, "7");
  assert.equal(first.button("Start now").disabled, true);
  const original = storedBefore;
  const reload = await harness({ storage, handler });
  assert.equal(attempts, 1, "reload must not automatically start or replay");
  await reload.click("Retry retained START");
  assert.deepEqual(storedBefore, original);
  assert.equal(reload.input("Selected operation ID").value, "19");
});

test("owner watering mounts the live queue and disposes it on route exit", async () => {
  const h = await harness();
  assert.equal(h.queueMounts.mounted, 1);
  assert.equal(h.queueMounts.disposed, 0);
  vm.runInContext("leaveWatering()", h.context);
  assert.equal(h.queueMounts.disposed, 1);
});

test("explicit arm and STOP/ABORT are independent of invalid zone/editor values", async () => {
  const h = await harness();
  assert.equal(h.button("Start now").disabled, true);
  await h.click("Arm this revision");
  assert.deepEqual(h.calls.find(c => c.path === "/control/arm").body, { expected_revision: "7" });
  h.input("Selected operation ID").value = "18446744073709551614";
  await h.click("Stop");
  assert.deepEqual(h.calls.find(c => c.path === "/operations/stop").body, { id: "18446744073709551614" });
  h.input("Selected operation ID").value = "invalid";
  h.input("Owner zone JSON editor (IDs and volumes are decimal strings)").value = "{";
  await h.click("Abort");
  assert.deepEqual(h.calls.find(c => c.path === "/operations/abort").body, {});
  assert.match(h.all().find(n => n.role === "alert").textContent, /Global ABORT requested/);
  assert.equal(h.calls.filter(c => /arm|resume|revoke|clear/.test(c.path)).length, 1);
  assert.equal(h.calls.some(c => c.path.startsWith("/watering/")), false);
});

test("server rejection retains body/key, exposes reason, and requires explicit new request", async () => {
  const h = await harness({ handler: call => call.path === "/operations/start" ?
    { httpStatus: 409, error: "invalid_state", ready: true, durable: true } : null });
  h.select(); await h.click("Start now");
  assert.match(h.all().find(n => n.role === "alert").textContent, /invalid_state/);
  const original = h.calls.find(c => c.path === "/operations/start").body;
  await h.click("Retry retained START");
  assert.deepEqual(h.calls.filter(c => c.path === "/operations/start")[1].body, original);
  assert.ok(h.storage.has(key));
  await h.click("New request after terminal result or rejection");
  assert.equal(h.storage.has(key), false);
});

test("failed STOP and incomplete ABORT are never presented as successful acknowledgements", async () => {
  const h = await harness({ handler: call => {
    if (call.path === "/operations/stop") return { httpStatus: 404, error: "not_active" };
    if (call.path === "/operations/abort") return { httpStatus: 503, error: "abort_incomplete", abort_requested: true };
  } });
  h.input("Selected operation ID").value = "19";
  await h.click("Stop"); assert.match(h.all().find(n => n.role === "alert").textContent, /not_active/);
  await h.click("Abort"); assert.match(h.all().find(n => n.role === "alert").textContent, /abort_incomplete/);
  assert.doesNotMatch(h.all().find(n => n.role === "alert").textContent, /Global ABORT requested| ok/);
});

test("network failure on retry removes previous definite rejection permission", async () => {
  let attempts = 0;
  const h = await harness({ handler: call => {
    if (call.path === "/operations/start") {
      if (++attempts === 1) return { httpStatus: 409, error: "invalid_state", ready: true, durable: true };
      throw new Error("lost retry response");
    }
  } });
  h.select(); await h.click("Start now");
  assert.equal(JSON.parse(h.storage.get(key)).rejected, true);
  await h.click("Retry retained START");
  assert.equal(h.button("New request after terminal result or rejection").disabled, true);
  assert.equal(JSON.parse(h.storage.get(key)).rejected, false);
});

test("late operation reads and earlier load generations cannot overwrite newer views", async () => {
  let release, releaseLoad, delayLoads = false, loadCalls = 0;
  const pending = new Promise(resolve => { release = resolve; });
  const pendingLoad = new Promise(resolve => { releaseLoad = resolve; });
  const h = await harness({ handler: async call => {
    if (call.path === "/operations?id=1") { await pending; return operation({ id: "1", phase: 10, outcome: 1 }); }
    if (call.path === "/operations?id=2") return operation({ id: "2", phase: 10, outcome: 4 });
    if (delayLoads && call.path === "/config/owner") {
      if (++loadCalls === 1) { await pendingLoad; return { available: true, ready: true, revision: "8" }; }
      return { available: true, ready: true, revision: "9" };
    }
    if (delayLoads && call.path.startsWith("/config/owner/zones?")) return { revision: "9", zones: [zone], next_offset: null };
  } });
  h.input("Selected operation ID").value = "1"; await h.click("Read operation");
  h.input("Selected operation ID").value = "2"; h.input("Selected operation ID").listeners.input();
  await h.click("Read operation"); release(); await flush();
  const status = h.all().find(n => n.role === "status").textContent;
  assert.match(status, /Terminal: Uncertain/); assert.doesNotMatch(status, /Completed/);
  delayLoads = true;
  const earlier = vm.runInContext("loadWatering()", h.context);
  await flush();
  const later = vm.runInContext("loadWatering()", h.context);
  await later; await flush();
  assert.ok(h.all().some(n => n.textContent === "Configuration revision: 9"));
  releaseLoad(); await earlier; await flush();
  assert.ok(h.all().some(n => n.textContent === "Configuration revision: 9"));
  assert.equal(h.all().some(n => n.textContent === "Configuration revision: 8"), false);
});

test("terminal failure distinguishes requested and measured common-meter volume", async () => {
  const h = await harness({ handler: call => call.path.startsWith("/operations?id=") ?
    operation({ phase: 10, outcome: 3, common_meter_ul: "1234", uncertain_ul: "500" }) : null });
  h.input("Selected operation ID").value = "19"; await h.click("Read operation");
  const status = h.all().find(n => n.role === "status").textContent;
  assert.match(status, /Terminal: Failed/);
  assert.match(status, /Requested \(uL\): 200000/);
  assert.match(status, /Measured at common meter, not destination \(uL\): 1234/);
  assert.match(status, /Uncertain volume \(uL\): 500/);
});

test("CAS zone editor keeps loaded revision despite later refresh", async () => {
  let revision = "7";
  const h = await harness({ handler: call => {
    if (call.path === "/config/owner") return { available: true, ready: true, revision };
    if (call.path.startsWith("/config/owner/zones?")) return { revision, zones: [zone], next_offset: null };
  } });
  h.select(); await h.click("Load selected zone for editing");
  revision = "8"; await h.click("Refresh owner configuration");
  await h.click("Save zone at loaded revision");
  assert.deepEqual(h.calls.find(c => c.path === "/config/owner/zones").body, { expected_revision: "7", zone });
});

test("revision-pinned zone pagination includes later pages", async () => {
  const h = await harness({ handler: call => call.path.startsWith("/config/owner/zones?") ?
    { revision: "7", zones: [zone], next_offset: call.path.includes("offset=4") ? null : 4 } : null });
  assert.deepEqual(h.calls.filter(c => c.path.startsWith("/config/owner/zones?")).map(c => c.path), [
    "/config/owner/zones?offset=0&expected_revision=7", "/config/owner/zones?offset=4&expected_revision=7",
  ]);
});

test("zone editor removes read-only derived moisture dose from owner readback", async () => {
  const h = await harness({ handler: call => call.path.startsWith("/config/owner/zones?") ?
    { revision: "7", next_offset: null, zones: [{ ...zone, moisture: { dose_ul: "200000", daily_cap_ul: "1000000" } }] } : null });
  h.select(); await h.click("Load selected zone for editing"); await h.click("Save zone at loaded revision");
  const body = h.calls.find(c => c.path === "/config/owner/zones").body;
  assert.deepEqual(body.zone.moisture, { daily_cap_ul: "1000000" });
});

test("new OFF-zone template uses explicit device bindings and reviewed revision", async () => {
  const h = await harness();
  await h.click("New OFF zone template (enter commissioned device bindings)");
  await h.click("Save zone at loaded revision");
  const body = h.calls.find(c => c.path === "/config/owner/zones").body;
  assert.equal(body.expected_revision, "7"); assert.equal(body.zone.id, "0"); assert.equal(body.zone.policy, 0);
});

test("blocked storage prevents first START send while ABORT remains usable", async () => {
  const h = await harness({ blockedStorage: true }); h.select(); await h.click("Start now");
  assert.equal(h.calls.some(c => c.path === "/operations/start"), false);
  await h.click("Abort"); assert.ok(h.calls.some(c => c.path === "/operations/abort"));
});

test("corrupt retained intent blocks START and targeted STOP, not global ABORT", async () => {
  const h = await harness({ storage: new Map([[key, "invalid json"]]) });
  h.select(); assert.equal(h.button("Start now").disabled, true);
  h.input("Selected operation ID").value = "19"; await h.click("Stop"); await h.click("Abort");
  assert.equal(h.calls.some(c => c.path === "/operations/stop"), false);
  assert.ok(h.calls.some(c => c.path === "/operations/abort"));
});

test("owner read failure does not expose legacy mutations or remove emergency controls", async () => {
  const h = await harness({ handler: call => call.path === "/config/owner" ?
    { httpStatus: 503, error: "storage_failure" } : null });
  await h.click("Abort");
  assert.ok(h.calls.some(c => c.path === "/operations/abort"));
  assert.equal(h.calls.some(c => c.path === "/config/watering"), false);
});

for (const flags of [
  { available: false, ready: false, durable: false },
  { available: false, ready: false, durable: true },
  { available: true, ready: false, durable: true },
  { available: false, ready: true, durable: false },
]) {
  test("owner endpoint presence prevents legacy fallback and zone reads: " + JSON.stringify(flags), async () => {
    const h = await harness({ handler: call => call.path === "/config/owner" ? { ...flags, revision: "7" } : null });
    assert.ok(h.input("Commissioned zone"));
    assert.equal(h.button("Start now").disabled, true);
    assert.equal(h.calls.filter(c => c.path === "/config/owner").length, 1);
    assert.equal(h.calls.some(c => /^\/config\/(watering|schedule|lanes|zones)$/.test(c.path)), false);
    assert.equal(h.calls.some(c => c.path.startsWith("/config/owner/zones?")), false);
    h.input("Selected operation ID").value = "19";
    await h.click("Read operation"); await h.click("Stop"); await h.click("Abort");
    assert.ok(h.calls.some(c => c.path === "/operations/stop"));
    assert.ok(h.calls.some(c => c.path === "/operations/abort"));
    assert.equal(h.calls.some(c => c.path.startsWith("/watering/")), false);
  });
}

test("an explicitly missing owner endpoint enables legacy watering", async () => {
  const h = await harness({ handler: call => call.path === "/config/owner" ? { httpStatus: 404, error: "not_found" } : null });
  for (const path of ["/config/watering", "/config/schedule", "/config/lanes", "/config/zones"]) {
    assert.ok(h.calls.some(c => c.path === path), path);
  }
  assert.equal(h.input("Commissioned zone"), undefined);
  await h.click("Start now");
  assert.ok(h.calls.some(c => c.path === "/watering/start"));
});

test("an explicitly detached owner enables legacy watering", async () => {
  const h = await harness({ handler: call => call.path === "/config/owner" ?
    { attached: false, available: false, ready: false, durable: false } : null });
  for (const path of ["/config/watering", "/config/schedule", "/config/lanes", "/config/zones"]) {
    assert.ok(h.calls.some(c => c.path === path), path);
  }
  assert.equal(h.input("Commissioned zone"), undefined);
});

test("owner refresh skips unavailable zones, clears selection and recovers only after readiness", async () => {
  let ready = false;
  const h = await harness({ handler: call => call.path === "/config/owner" ?
    { available: ready, ready, durable: true, revision: "7" } : null });
  assert.equal(h.calls.some(c => c.path.startsWith("/config/owner/zones?")), false);
  ready = true; await h.click("Refresh owner configuration");
  h.select(); await flush();
  assert.equal(h.button("Start now").disabled, false);
  const reads = h.calls.filter(c => c.path.startsWith("/config/owner/zones?")).length;
  ready = false; await h.click("Refresh owner configuration");
  assert.equal(h.calls.filter(c => c.path.startsWith("/config/owner/zones?")).length, reads);
  assert.equal(h.input("Commissioned zone").value, "");
  assert.equal(h.button("Start now").disabled, true);
  h.input("Commissioned zone").value = "1";
  h.input("Commissioned zone").listeners.change(); await flush();
  h.button("Start now").listeners.click(); await flush();
  assert.equal(h.calls.some(c => c.path === "/operations/start"), false);
  await h.click("Abort");
  assert.ok(h.calls.some(c => c.path === "/operations/abort"));
});

for (const lateStatus of [200, 400, 409]) {
  test("late START " + lateStatus + " cannot overwrite a newer ambiguous intent after remount", async () => {
    let release, starts = 0;
    const delayed = new Promise(resolve => { release = resolve; });
    const h = await harness({ handler: async call => {
      if (call.path !== "/operations/start") return;
      const count = ++starts;
      if (count === 1) {
        await delayed;
        return lateStatus === 200 ? operation({ client_key: call.body.idempotency_key }) :
          { httpStatus: lateStatus, error: "invalid_state" };
      }
      if (count === 2) return operation({ client_key: call.body.idempotency_key, phase: 10, outcome: 1 });
      throw new Error("second request response lost");
    } });
    h.select(); await h.click("Start now");
    const first = JSON.parse(h.storage.get(key));
    assert.equal(first.authority, authorityId);
    await vm.runInContext("loadWatering()", h.context); await flush();
    await h.click("Retry retained START");
    assert.equal(JSON.parse(h.storage.get(key)).terminal, true);
    await h.click("New request after terminal result or rejection");
    h.select(); await h.click("Start now");
    const secondRaw = h.storage.get(key);
    assert.notEqual(JSON.parse(secondRaw).body.idempotency_key, first.body.idempotency_key);
    release(); await flush();
    assert.equal(h.storage.get(key), secondRaw, "old START success/error must not touch the new request");
  });
}

test("same-key stale renderer cannot regress newer terminal metadata or remove a replacement intent", async () => {
  let release, count = 0;
  const pending = new Promise(resolve => { release = resolve; });
  const storage = new Map();
  const first = await harness({ storage, handler: async call => {
    if (call.path === "/operations/start") {
      await pending; return operation({ client_key: call.body.idempotency_key });
    }
  } });
  first.select(); await first.click("Start now");
  const newer = await harness({ storage, handler: call => {
    if (call.path === "/operations/start") {
      if (++count === 1) return operation({ client_key: call.body.idempotency_key, phase: 10, outcome: 1 });
      throw new Error("new request response lost");
    }
  } });
  await newer.click("Retry retained START");
  const terminalRaw = storage.get(key);
  release(); await flush();
  assert.equal(storage.get(key), terminalRaw, "even identical key/body must not regress newer metadata");
  const restored = await harness({ storage, handler: call => call.path.startsWith("/operations?id=") ?
    operation({ client_key: JSON.parse(storage.get(key)).body.idempotency_key, phase: 10, outcome: 1 }) : null });
  const staleDelete = restored.button("New request after terminal result or rejection");
  await newer.click("New request after terminal result or rejection");
  newer.select(); await newer.click("Start now");
  const replacement = storage.get(key);
  staleDelete.listeners.click(); await flush();
  assert.equal(storage.get(key), replacement, "old discard permission must not delete a new request");
});

test("first START authority preflight cannot clobber an intent created by another renderer", async () => {
  let release;
  const pending = new Promise(resolve => { release = resolve; });
  const storage = new Map();
  const first = await harness({ storage, handler: async call => {
    if (call.path === "/operations/authority") { await pending; return { identity: authorityId }; }
  } });
  first.select(); await first.click("Start now");
  const other = await harness({ storage, handler: call => {
    if (call.path === "/operations/start") throw new Error("response lost");
  } });
  other.select(); await other.click("Start now");
  const raw = storage.get(key);
  release(); await flush();
  assert.equal(storage.get(key), raw);
  assert.equal(first.calls.some(c => c.path === "/operations/start"), false);
});

const retainedIntent = (patch = {}) => ({ authority: authorityId, id: "19", terminal: false,
  body: { zone_id: "1", expected_revision: "7", idempotency_key: "1".repeat(32) }, ...patch });

for (const [name, mismatch] of Object.entries({ zone: { zone_id: "2" }, revision: { effective_revision: "8" },
  key: { client_key: "2".repeat(32) }, authority: { authority: "b".repeat(32) },
  nullAuthority: { authority: null }, missingAuthority: { authority: undefined }, missingKey: { client_key: undefined } })) {
  test("reused operation ID with wrong " + name + " cannot resolve or STOP a retained intent", async () => {
    const raw = JSON.stringify(retainedIntent());
    const h = await harness({ storage: new Map([[key, raw]]), handler: call => call.path.startsWith("/operations?id=") ?
      operation({ phase: 10, outcome: 1, ...mismatch }) : null });
    assert.equal(h.storage.get(key), raw);
    assert.equal(h.button("New request after terminal result or rejection").disabled, true);
    assert.equal(h.button("Retry retained START").disabled, true);
    assert.match(h.all().find(n => n.role === "status").textContent, /provenance is missing or changed/);
    await h.click("Stop");
    assert.equal(h.calls.some(c => c.path === "/operations/stop"), false);
    await h.click("Abort"); assert.ok(h.calls.some(c => c.path === "/operations/abort"));
    assert.equal(h.storage.get(key), raw);
  });
}

test("legacy retained intent without authority remains ambiguous even with matching terminal readback", async () => {
  const legacy = retainedIntent({ authority: undefined, terminal: true, rejected: true });
  const raw = JSON.stringify(legacy);
  const h = await harness({ storage: new Map([[key, raw]]), handler: call => call.path.startsWith("/operations?id=") ?
    operation({ phase: 10, outcome: 1 }) : null });
  assert.equal(h.storage.get(key), raw);
  assert.equal(h.button("Retry retained START").disabled, true);
  assert.equal(h.button("New request after terminal result or rejection").disabled, true);
  h.button("Retry retained START").listeners.click();
  h.button("New request after terminal result or rejection").listeners.click(); await flush();
  await h.click("Stop"); await h.click("Abort");
  assert.equal(h.calls.some(c => c.path === "/operations/start" || c.path === "/operations/stop"), false);
  assert.equal(h.storage.get(key), raw, "missing authority must never be assigned from the current server");
});

for (const change of ["authority", "view"]) {
  test("retained STOP rechecks current " + change + " before sending a mutation", async () => {
    let changed = false;
    const raw = JSON.stringify(retainedIntent());
    const h = await harness({ storage: new Map([[key, raw]]), handler: call => {
      if (changed && change === "authority" && call.path === "/operations/authority") return { identity: "b".repeat(32) };
      if (changed && change === "view" && call.path.startsWith("/operations?id=")) return operation({ client_key: "2".repeat(32) });
    } });
    const currentRaw = h.storage.get(key);
    changed = true; await h.click("Stop");
    assert.equal(h.calls.some(c => c.path === "/operations/stop"), false);
    assert.equal(h.storage.get(key), currentRaw);
    assert.equal(h.button("Retry retained START").disabled, true);
    await h.click("Abort"); assert.ok(h.calls.some(c => c.path === "/operations/abort"));
  });
}

test("discard rechecks authority and cannot remove a terminal intent from a replaced ledger", async () => {
  let changed = false;
  const h = await harness({ storage: new Map([[key, JSON.stringify(retainedIntent())]]), handler: call => {
    if (call.path.startsWith("/operations?id=")) return operation({ phase: 10, outcome: 1 });
    if (changed && call.path === "/operations/authority") return { identity: "b".repeat(32) };
  } });
  assert.equal(h.button("New request after terminal result or rejection").disabled, false);
  const raw = h.storage.get(key);
  changed = true; await h.click("New request after terminal result or rejection");
  assert.equal(h.storage.get(key), raw);
  assert.equal(h.button("New request after terminal result or rejection").disabled, true);
});

test("START response with an unrelated actual client key cannot bind or resolve the retained request", async () => {
  const h = await harness({ handler: call => call.path === "/operations/start" ?
    operation({ client_key: "2".repeat(32), phase: 10, outcome: 1 }) : null });
  h.select(); await h.click("Start now");
  const retained = JSON.parse(h.storage.get(key));
  assert.equal(retained.id, undefined); assert.notEqual(retained.terminal, true);
  assert.equal(h.button("New request after terminal result or rejection").disabled, true);
  assert.equal(h.button("Retry retained START").disabled, true);
});

for (const [name, response] of Object.entries({ replacement: { identity: "b".repeat(32) },
  missing: { httpStatus: 503, error: "authority_unavailable" }, malformed: { identity: null } })) {
  test("authority " + name + " blocks retry before POST and removes discard permission", async () => {
    let changed = false;
    const h = await harness({ handler: call => {
      if (call.path === "/operations/start") return { httpStatus: 409, error: "invalid_state", ready: true, durable: true };
      if (changed && call.path === "/operations/authority") return response;
    } });
    h.select(); await h.click("Start now");
    const raw = h.storage.get(key);
    assert.equal(h.button("New request after terminal result or rejection").disabled, false);
    changed = true; await h.click("Retry retained START");
    assert.equal(h.calls.filter(c => c.path === "/operations/start").length, 1);
    assert.equal(h.storage.get(key), raw);
    assert.equal(h.button("New request after terminal result or rejection").disabled, true);
    assert.equal(h.button("Retry retained START").disabled, true);
  });
}

test("missing first-send authority prevents persistence and START; global ABORT remains available", async () => {
  const h = await harness({ handler: call => call.path === "/operations/authority" ?
    { httpStatus: 503, error: "authority_unavailable" } : null });
  h.select(); await h.click("Start now");
  assert.equal(h.storage.has(key), false);
  assert.equal(h.calls.some(c => c.path === "/operations/start"), false);
  await h.click("Abort"); assert.ok(h.calls.some(c => c.path === "/operations/abort"));
});

test("late operation poll cannot resolve a newer retained request", async () => {
  let release;
  const pending = new Promise(resolve => { release = resolve; });
  const storage = new Map([[key, JSON.stringify(retainedIntent())]]);
  const first = await harness({ storage, handler: async call => {
    if (call.path.startsWith("/operations?id=")) { await pending; return operation({ phase: 10, outcome: 1 }); }
  } });
  const newer = retainedIntent({ id: undefined, body: { zone_id: "1", expected_revision: "8", idempotency_key: "3".repeat(32) } });
  const raw = JSON.stringify(newer); storage.set(key, raw);
  release(); await flush();
  assert.equal(storage.get(key), raw);
  assert.doesNotMatch(first.all().find(n => n.role === "status").textContent, /Completed/);
});

test("multiple scoped admission blockers disable only new START and remain visible as stable codes", async () => {
  const h = await harness({ handler: call => call.path.startsWith("/control/readiness") ? readinessView(
    new URL("http://wc" + call.path).searchParams.get("zone_id"), {
      reasons: [{ code: "run_not_owned", scope: "global", impact: "admission" },
        { code: "budget_not_ready", scope: "global", impact: "admission" }],
      selected_zone: call.path.includes("zone_id=") ? { zone_id: "1", armed: false,
        reasons: [{ code: "zone_disarmed", scope: "zone", impact: "admission" }] } : null,
    }) : null });
  h.select(); await flush();
  assert.equal(h.button("Start now").disabled, true);
  assert.equal(h.button("Arm this revision").disabled, false);
  const diagnostics = h.input("Known readiness diagnostics").textContent;
  assert.match(diagnostics, /global: run_not_owned/); assert.match(diagnostics, /global: budget_not_ready/);
  assert.match(diagnostics, /zone: zone_disarmed/); assert.match(diagnostics, /eligibility_complete=false/);
  h.button("Start now").listeners.click(); await flush();
  assert.equal(h.calls.some(c => c.path === "/operations/start"), false);
  await h.click("Arm this revision"); assert.ok(h.calls.some(c => c.path === "/control/arm"));
});

test("incomplete and ineligible diagnostic booleans alone are not a permanent manual START inhibit", async () => {
  const h = await harness(); h.select(); await flush();
  assert.equal(h.button("Start now").disabled, false);
  assert.match(h.input("Known readiness diagnostics").textContent, /Eligibility remains incomplete, not permission/);
  await h.click("Start now"); assert.ok(h.calls.some(c => c.path === "/operations/start"));
});

const queueView = (patch = {}) => ({ waiting: 1, capacity: 4, admitted: 2, admission_capacity: 4,
  has_capacity: true, deadline_includes_wait: true, ...patch });
const busyReadiness = (selected, patch = {}) => readinessView(selected, { busy: true, queue: queueView(),
  reasons: [{ code: "busy", scope: "global" }], ...patch });

test("another client's busy operation permits one explicit queued intent only with qualified queue capacity", async () => {
  const h = await harness({ handler: call => call.path.startsWith("/control/readiness") ?
    busyReadiness(new URL("http://wc" + call.path).searchParams.get("zone_id")) : null });
  h.select(); await flush();
  assert.equal(h.button("Queue request").disabled, false);
  assert.match(h.text(), /Waiting queue: 1 \/ 4/); assert.match(h.text(), /2 \/ 4/);
  assert.match(h.text(), /Waiting time consumes the original delivery deadline/);
  assert.match(h.input("Known readiness diagnostics").textContent, /global: busy/);
  await h.click("Queue request");
  assert.equal(h.calls.filter(c => c.path === "/operations/start").length, 1);
  assert.match(h.all().find(n => n.role === "status").textContent, /Queued/);
  assert.equal(h.button("Start now").disabled, true);
});

test("full, absent and inconsistent queue metadata cannot turn busy into admission permission", async () => {
  const invalid = [undefined, null, queueView({ waiting: 3, admitted: 4, has_capacity: false }),
    queueView({ waiting: 4, admitted: 4, has_capacity: false }), queueView({ has_capacity: false }),
    queueView({ has_capacity: "true" }), queueView({ capacity: 5 }), queueView({ waiting: 3, admitted: 2 }),
    queueView({ waiting: -1 }), queueView({ deadline_includes_wait: false })];
  for (const queue of invalid) {
    const h = await harness({ handler: call => call.path.startsWith("/control/readiness") ?
      busyReadiness(new URL("http://wc" + call.path).searchParams.get("zone_id"), { queue }) : null });
    h.select(); await flush();
    assert.equal(h.button("Start now").disabled, true);
    h.button("Start now").listeners.click(); await flush();
    assert.equal(h.calls.some(c => c.path === "/operations/start"), false);
  }
});

test("queue capacity does not bypass other global or selected-zone inhibitors", async () => {
  for (const reason of [{ code: "run_revoked", scope: "global" }, { code: "budget_not_ready", scope: "global" },
    { code: "zone_disarmed", scope: "zone" }, { code: "busy", scope: "zone" }]) {
    const h = await harness({ handler: call => call.path.startsWith("/control/readiness") ? busyReadiness(
      new URL("http://wc" + call.path).searchParams.get("zone_id"), {
        reasons: [{ code: "busy", scope: "global" }, reason] }) : null });
    h.select(); await flush();
    assert.equal(h.button("Queue request").disabled, true);
    h.button("Queue request").listeners.click(); await flush();
    assert.equal(h.calls.some(c => c.path === "/operations/start"), false);
  }
});

test("queue fullness is definitive only for a first unambiguous refusal, never a lost-response retry", async () => {
  for (const ambiguous of [false, true]) {
    const storage = ambiguous ? new Map([[key, JSON.stringify(retainedIntent({ transport_version: 1,
      ambiguous: true, in_flight: false, rejected: false }))]]) : new Map();
    const h = await harness({ storage, handler: call => call.path === "/operations/start" ?
      { httpStatus: 409, error: "queue_full", ready: true, durable: true } : null });
    h.select(); await flush(); await h.click(ambiguous ? "Retry retained START" : "Start now");
    const saved = JSON.parse(storage.get(key));
    assert.equal(saved.rejected, !ambiguous); assert.equal(saved.ambiguous, ambiguous);
  }
});

test("expired queued results show their recorded cause without an automatic new request", async () => {
  for (const [rejection, text] of [[11, /Original deadline expired/], [5, /Eligibility window closed/]]) {
    const h = await harness({ handler: call => call.path.startsWith("/operations?id=") ? operation({
      id: "19", phase: 10, outcome: 2, rejection, common_meter_ul: "0", uncertain_ul: "0" }) : null });
    h.input("Selected operation ID").value = "19"; await h.click("Read operation");
    assert.match(h.all().find(n => n.role === "status").textContent, text);
    assert.equal(h.calls.some(c => c.path === "/operations/start"), false);
  }
});

test("global clock-invalid trigger diagnostics do not disable manual monotonic watering", async () => {
  const h = await harness({ handler: call => call.path.startsWith("/control/readiness") ? readinessView(
    new URL("http://wc" + call.path).searchParams.get("zone_id"), { clock_valid: false, global_ready: false,
      reasons: [{ code: "clock_invalid", scope: "global", impact: "trigger_only" }] }) : null });
  h.select(); await flush();
  assert.equal(h.button("Start now").disabled, false);
  assert.match(h.input("Known readiness diagnostics").textContent, /global: clock_invalid/);
  await h.click("Start now"); assert.ok(h.calls.some(c => c.path === "/operations/start"));
});

test("missing readiness blocks new START but lookup, STOP, ABORT and arm remain usable", async () => {
  const h = await harness({ handler: call => call.path.startsWith("/control/readiness") ?
    { httpStatus: 503, reason: "readiness_unavailable" } : null });
  h.select(); await flush();
  assert.equal(h.button("Start now").disabled, true);
  assert.match(h.input("Known readiness diagnostics").textContent, /snapshot missing, stale or mismatched/);
  await h.click("Arm this revision");
  h.input("Selected operation ID").value = "19";
  await h.click("Read operation"); await h.click("Stop"); await h.click("Abort");
  for (const route of ["/control/arm", "/operations/stop", "/operations/abort"]) assert.ok(h.calls.some(c => c.path === route));
  assert.equal(h.calls.some(c => c.path === "/operations/start"), false);
});

test("inhibited readiness does not change retained key/body or block retry and protective controls", async () => {
  const h = await harness({ storage: new Map([[key, JSON.stringify(retainedIntent())]]), handler: call =>
    call.path.startsWith("/control/readiness") ? readinessView(new URL("http://wc" + call.path).searchParams.get("zone_id"), {
      reasons: [{ code: "control_suspended", scope: "global", impact: "admission" }],
    }) : null });
  h.select(); await flush();
  const body = JSON.parse(h.storage.get(key)).body;
  assert.equal(h.button("Start now").disabled, true); assert.equal(h.button("Retry retained START").disabled, false);
  await h.click("Retry retained START");
  assert.deepEqual(h.calls.find(c => c.path === "/operations/start").body, body);
  await h.click("Read operation"); await h.click("Stop"); await h.click("Abort");
  assert.deepEqual(JSON.parse(h.storage.get(key)).body, body);
  assert.ok(h.calls.some(c => c.path === "/operations/stop")); assert.ok(h.calls.some(c => c.path === "/operations/abort"));
});

test("repeated source sample cannot be re-dated fresh by polling after local monotonic expiry", async () => {
  const h = await harness({ handler: call => call.path.startsWith("/control/readiness") ?
    readinessView(new URL("http://wc" + call.path).searchParams.get("zone_id")) : null });
  h.select(); await flush(); assert.equal(h.button("Start now").disabled, false);
  await h.advance(5000);
  assert.equal(h.button("Start now").disabled, true);
  assert.match(h.input("Known readiness diagnostics").textContent, /snapshot missing, stale or mismatched/);
  h.button("Start now").listeners.click(); await flush();
  assert.equal(h.calls.some(c => c.path === "/operations/start"), false);
  assert.equal(h.storage.has(key), false);
});

test("slow readiness response is aged from acquisition, never its eventual arrival", async () => {
  let release;
  const pending = new Promise(resolve => { release = resolve; });
  const h = await harness({ handler: async call => {
    if (call.path.startsWith("/control/readiness?")) { await pending; return readinessView("1", { observed_at_us: "2000000" }); }
  } });
  h.select(); await flush(); await h.advance(6000); release(); await flush();
  assert.equal(h.button("Start now").disabled, true);
  assert.equal(h.storage.has(key), false);
});

test("late selected-zone readiness cannot replace a newer selection snapshot", async () => {
  let release;
  const pending = new Promise(resolve => { release = resolve; });
  const h = await harness({ handler: async call => {
    if (call.path.startsWith("/config/owner/zones?")) return { revision: "7", zones: [zone, { ...zone, id: "2" }], next_offset: null };
    if (call.path === "/control/readiness?zone_id=1") {
      await pending; return readinessView("1", { observed_at_us: "3000000", reasons: [{ code: "run_revoked", scope: "global" }] });
    }
    if (call.path === "/control/readiness?zone_id=2") return readinessView("2", { observed_at_us: "2000000" });
  } });
  h.select(); await flush();
  h.input("Commissioned zone").value = "2"; h.input("Commissioned zone").listeners.change(); await flush();
  assert.equal(h.button("Start now").disabled, false);
  release(); await flush();
  assert.equal(h.button("Start now").disabled, false);
  assert.doesNotMatch(h.input("Known readiness diagnostics").textContent, /run_revoked/);
});

test("readiness revision mismatch cannot enable a new START", async () => {
  const h = await harness({ handler: call => call.path.startsWith("/control/readiness") ? readinessView(
    new URL("http://wc" + call.path).searchParams.get("zone_id"), { effective_revision: "8" }) : null });
  h.select(); await flush(); assert.equal(h.button("Start now").disabled, true);
  assert.equal(h.button("Arm this revision").disabled, false);
  assert.equal(h.storage.has(key), false);
});

test("new START rechecks freshness after an asynchronous authority preflight", async () => {
  let release;
  const pending = new Promise(resolve => { release = resolve; });
  const h = await harness({ handler: async call => {
    if (call.path.startsWith("/control/readiness")) return readinessView(new URL("http://wc" + call.path).searchParams.get("zone_id"));
    if (call.path === "/operations/authority") { await pending; return { identity: authorityId }; }
  } });
  h.select(); await h.click("Start now"); await h.advance(6000); release(); await flush();
  assert.equal(h.calls.some(c => c.path === "/operations/start"), false);
  assert.equal(h.storage.has(key), false);
});

test("readiness polling has one bounded request, retries slowly and aborts on remount", async () => {
  const signals = [];
  const h = await harness({ handler: (call, storage, options) => {
    if (call.path.startsWith("/control/readiness?")) return new Promise((resolve, reject) => {
      signals.push(options.signal);
      options.signal.addEventListener("abort", () => reject(new Error("aborted")), { once: true });
    });
  } });
  h.select(); await flush(); assert.equal(signals.length, 1);
  await h.advance(2000); assert.equal(signals.length, 1);
  await h.advance(1000); assert.equal(signals[0].aborted, true);
  await h.advance(2000); assert.equal(signals.length, 2);
  await vm.runInContext("loadWatering()", h.context); await flush();
  assert.equal(signals[1].aborted, true);
  assert.equal(h.calls.some(c => c.body !== undefined), false, "background readiness must have no POST side effects");
});

const policyField = (h, name) => h.input(vm.runInContext('t("watering_policy_field_' + name + '")', h.context));
const setPolicyField = (h, name, value) => {
  const input = policyField(h, name); input.value = value;
  (input.listeners.input || input.listeners.change)();
};
const previewView = (patch = {}) => ({ zone_id: "1", revision: "7", effective_revision: "7", policy: 1,
  eligibility_only: true, permission: false, reason: "occurrence_available",
  occurrence_utc_epoch_s: "1794809700", window_close_utc_epoch_s: "1794813300", ...patch });

const inspectionLabel = (h, key) => vm.runInContext('t("' + key + '")', h.context);
const inspectClick = (h, key) => h.click(inspectionLabel(h, key));
const inspectionText = (h, key) => h.input(inspectionLabel(h, key)).textContent;
const emptyMoisture = { dose_ul: "0", daily_cap_ul: "0", campaign_cap_ul: "0", dry_threshold_permille: 0,
  wet_threshold_permille: 0, soak_minutes: 0, max_sample_age_us: "0", sensor_warmup_us: "0", max_campaign_doses: 0 };
const emptyRecurrence = { kind: 0, weekday_mask: 0, n_days: 0, day_of_month: 0, anchor_epoch: "0",
  hour: 0, minute: 0, window_minutes: 0 };
const inspectionZone = (patch = {}) => ({ ...zone, moisture: { ...emptyMoisture }, ...patch });
const validationView = (patch = {}) => ({ revision: "7", valid: true, field: "zone", reason: "valid",
  permission: false, reservation: false, normalized_candidate: inspectionZone(), effective_dose_ul: "200000", ...patch });
const explanationView = (patch = {}) => ({ zone_id: "1", revision: "7", effective_revision: "7", zone: inspectionZone(),
  recurrence_role: "configured_schedule", plant_multiplier: 4, effective_dose_ul: "200000", permission: false,
  classifications: { identity: "stored", binding: "stored", policy: "stored", recurrence: "stored", dose: "stored",
    effective_dose: "derived", moisture_dose: "inactive", runtime: "stored", ceiling: "stored", soil_binding: "inactive",
    presence_history: "unsupported" }, ...patch });

test("inspection controls and notices use the actual English dictionary rather than fallback keys", async () => {
  const h = await harness();
  for (const key of ["watering_validate_draft", "watering_validation_notice", "watering_validation_valid",
    "watering_validation_invalid", "watering_validation_local", "watering_inspection_unavailable",
    "watering_explain_saved", "watering_explanation_notice", "watering_inspection_pending"]) {
    assert.notEqual(inspectionLabel(h, key), key, "missing translation: " + key);
  }
  assert.ok(h.button("Validate draft")); assert.ok(h.button("Explain saved zone"));
});

test("valid draft inspection is pure, exact and never rewrites draft or grants permission", async () => {
  const wide = "9007199254740993", effective = "36028797018963972";
  const h = await harness({ handler: call => call.path === "/config/owner/validate" ? validationView({
    normalized_candidate: inspectionZone({ dose_ul: wide, volume_limit_ul: effective }), effective_dose_ul: effective }) : null });
  h.select(); await h.click("Load selected zone for editing");
  setPolicyField(h, "dose_ul", wide); setPolicyField(h, "volume_limit_ul", effective);
  await inspectClick(h, "watering_validate_draft");
  assert.match(inspectionText(h, "watering_validate_draft"), new RegExp(effective));
  assert.match(inspectionText(h, "watering_validate_draft"), /not permission|watering_validation_valid/);
  assert.equal(policyField(h, "dose_ul").value, wide);
  assert.equal(h.calls.filter(c => c.body).length, 1);
  assert.equal(h.calls.some(c => /\/zones$|\/control\/arm|\/operations\/start|\/preview/.test(c.path)), false);
  await h.click("Save zone at loaded revision");
  assert.deepEqual(h.calls.find(c => c.path === "/config/owner/validate").body,
    h.calls.find(c => c.path === "/config/owner/zones").body);
});

for (const [field, reason, policy] of [["zone", "invalid_identity_or_shape", "0"],
  ["dose_ul", "scaled_dose_overflow", "1"], ["moisture", "invalid_moisture_limits", "2"],
  ["soil_serial", "soil_binding_required", "2"], ["binding", "commissioning_projection_or_budget", "0"]]) {
  test("server draft rejection " + reason + " is distinct from transport errors and preserves values", async () => {
    const h = await harness({ handler: call => call.path === "/config/owner/validate" ? validationView({ valid: false,
      field, reason, normalized_candidate: null, effective_dose_ul: null }) : null });
    h.select(); await h.click("Load selected zone for editing"); setPolicyField(h, "policy", policy);
    if (policy === "2") for (const [name, value] of Object.entries(moisture)) setPolicyField(h, name, String(value));
    if (reason === "scaled_dose_overflow") setPolicyField(h, "dose_ul", "18446744073709551614");
    await inspectClick(h, "watering_validate_draft");
    assert.match(inspectionText(h, "watering_validate_draft"), new RegExp(field + ": " + reason));
    assert.equal(policyField(h, "policy").value, policy);
    assert.equal(h.calls.filter(c => c.body).length, 1);
    assert.equal(h.storage.has(key), false);
  });
}

test("new OFF draft validates without allocating its returned normalized ID into the draft", async () => {
  const h = await harness({ handler: call => call.path === "/config/owner/validate" ? validationView({ effective_dose_ul: "0",
    normalized_candidate: inspectionZone({ id: "2", pc_serial: 1, plant_count: 1, policy: 0, basis: 0,
      dose_ul: "0", volume_limit_ul: "0", max_runtime_us: "0", recurrence: emptyRecurrence }) }) : null });
  await h.click("New OFF zone template (enter commissioned device bindings)");
  await inspectClick(h, "watering_validate_draft");
  assert.match(inspectionText(h, "watering_validate_draft"), /not permission|watering_validation_valid/);
  assert.equal(policyField(h, "id").value, "0");
  assert.equal(h.calls.find(c => c.path === "/config/owner/validate").body.zone.id, "0");
});

for (const change of ["edit", "silent-edit", "import", "new", "selection", "revision", "remount", "dispose"]) {
  test("pending validation cannot label a newer draft valid after " + change, async () => {
    let release, signal, revision = "7";
    const pending = new Promise(resolve => { release = resolve; });
    const h = await harness({ handler: async (call, storage, options) => {
      if (call.path === "/config/owner") return { available: true, ready: true, revision };
      if (call.path.startsWith("/config/owner/zones?")) return { revision, zones: [zone, { ...zone, id: "2" }], next_offset: null };
      if (call.path === "/config/owner/validate") { signal = options.signal; await pending; return validationView(); }
    } });
    h.select(); await h.click("Load selected zone for editing");
    const oldOutput = h.input(inspectionLabel(h, "watering_validate_draft"));
    await inspectClick(h, "watering_validate_draft");
    if (change === "edit") setPolicyField(h, "dose_ul", "12345");
    if (change === "silent-edit") policyField(h, "dose_ul").value = "12345";
    if (change === "import") {
      const json = h.input("Owner zone JSON editor (IDs and volumes are decimal strings)");
      json.value = JSON.stringify({ ...zone, dose_ul: "12345" });
      await h.click("Import JSON into structured draft");
    }
    if (change === "new") await h.click("New OFF zone template (enter commissioned device bindings)");
    if (change === "selection") { const input = h.input("Commissioned zone"); input.value = "2"; input.listeners.change(); }
    if (change === "revision") { revision = "8"; await h.click("Refresh owner configuration"); }
    if (change === "remount") { await vm.runInContext("loadWatering()", h.context); await flush(); }
    if (change === "dispose") { await vm.runInContext("leaveWatering()", h.context); await flush(); }
    if (change !== "silent-edit") assert.equal(signal.aborted, true);
    const text = oldOutput.textContent;
    release(); await flush();
    assert.equal(oldOutput.textContent, text);
    assert.doesNotMatch(inspectionText(h, "watering_validate_draft"), /effective_dose_ul: 200000/);
  });
}

test("saved explanation is explicit, decimal-exact and distinct from unsaved structured draft", async () => {
  const wide = "9007199254740993";
  const h = await harness({ handler: call => call.path.startsWith("/config/owner/explain?") ? explanationView({
    effective_dose_ul: wide, zone: inspectionZone({ dose_ul: wide, max_runtime_us: wide, volume_limit_ul: wide }) }) : null });
  h.select(); await h.click("Load selected zone for editing"); setPolicyField(h, "dose_ul", "12345");
  await inspectClick(h, "watering_explain_saved");
  const text = inspectionText(h, "watering_explain_saved");
  assert.match(text, new RegExp(wide)); assert.match(text, /presence_history: unsupported/);
  assert.match(text, /recurrence_role: configured_schedule/); assert.match(text, /plant_multiplier: 4/);
  assert.match(text, /effective_dose: derived/); assert.match(text, /soil_binding: inactive/);
  assert.equal(policyField(h, "dose_ul").value, "12345");
  assert.equal(h.calls.some(c => c.body), false);
  assert.ok(h.calls.some(c => c.path === "/config/owner/explain?zone_id=1&expected_revision=7"));
});

for (const policy of [0, 2]) {
  test("saved policy " + policy + " explanation shows bounded current classifications only", async () => {
    const active = policy !== 0, isMoisture = policy === 2;
    const result = explanationView({ zone: inspectionZone({ policy,
      ...(!active ? { dose_ul: "0", volume_limit_ul: "0", max_runtime_us: "0", recurrence: emptyRecurrence } : {}),
      moisture: isMoisture ? { ...moisture, dose_ul: "200000" } : { ...emptyMoisture } }),
      recurrence_role: isMoisture ? "moisture_eligibility_only" : "inactive",
      effective_dose_ul: active ? "200000" : "0",
      classifications: { identity: "stored", binding: "stored", policy: "stored", recurrence: active ? "stored" : "inactive",
        dose: active ? "stored" : "inactive", effective_dose: active ? "derived" : "inactive",
        moisture_dose: isMoisture ? "derived" : "inactive", runtime: active ? "stored" : "inactive",
        ceiling: active ? "stored" : "inactive", soil_binding: isMoisture ? "stored" : "inactive", presence_history: "unsupported" } });
    const h = await harness({ handler: call => call.path.startsWith("/config/owner/explain?") ? result : null });
    h.select(); await inspectClick(h, "watering_explain_saved");
    const text = inspectionText(h, "watering_explain_saved");
    assert.match(text, new RegExp("recurrence_role: " + result.recurrence_role));
    assert.match(text, new RegExp("moisture_dose: " + result.classifications.moisture_dose));
    assert.match(text, /presence_history: unsupported/);
    assert.doesNotMatch(text, /historically inherited|originally omitted|historically explicit/);
    assert.equal(h.calls.some(c => c.body), false);
  });
}

test("completed validation is invalidated on field edit even if the draft later returns to its old values", async () => {
  const h = await harness({ handler: call => call.path === "/config/owner/validate" ? validationView() : null });
  h.select(); await h.click("Load selected zone for editing"); await inspectClick(h, "watering_validate_draft");
  assert.match(inspectionText(h, "watering_validate_draft"), /effective_dose_ul: 200000/);
  setPolicyField(h, "dose_ul", "12345"); setPolicyField(h, "dose_ul", zone.dose_ul);
  assert.doesNotMatch(inspectionText(h, "watering_validate_draft"), /effective_dose_ul: 200000/);
  assert.equal(h.calls.filter(c => c.path === "/config/owner/validate").length, 1);
});

for (const kind of ["validation", "explanation"]) {
  test("newer explicit " + kind + " request cancels old response and cannot be overwritten by its error", async () => {
    let release, signal, count = 0;
    const delayed = new Promise(resolve => { release = resolve; });
    const h = await harness({ handler: async (call, storage, options) => {
      if (call.path === "/config/owner/validate" || call.path.startsWith("/config/owner/explain?")) {
        if (++count === 1) { signal = options.signal; await delayed; return { httpStatus: 503, error: "old_failure" }; }
        return kind === "validation" ? validationView() : explanationView();
      }
    } });
    const key = kind === "validation" ? "watering_validate_draft" : "watering_explain_saved";
    h.select(); await h.click("Load selected zone for editing");
    await inspectClick(h, key); await inspectClick(h, key); assert.equal(signal.aborted, true);
    const text = inspectionText(h, key); assert.match(text, /effective_dose_ul: 200000/);
    release(); await flush(); assert.equal(inspectionText(h, key), text);
  });
}

for (const status of [404, 409, 503]) {
  test("saved explanation HTTP " + status + " remains unavailable without altering the draft", async () => {
    const h = await harness({ handler: call => call.path.startsWith("/config/owner/explain?") ?
      { httpStatus: status, error: "not_ready" } : null });
    h.select(); await h.click("Load selected zone for editing"); setPolicyField(h, "dose_ul", "12345");
    await inspectClick(h, "watering_explain_saved");
    assert.match(inspectionText(h, "watering_explain_saved"), /unknown|watering_inspection_unavailable/);
    assert.equal(policyField(h, "dose_ul").value, "12345"); assert.equal(h.calls.some(c => c.body), false);
  });
}

test("inspection deadline also bounds a stalled response body and cleanup cancels both independent inspections", async () => {
  const signals = [];
  const h = await harness({ handler: (call, storage, options) => {
    if (call.path === "/config/owner/validate" || call.path.startsWith("/config/owner/explain?")) {
      signals.push(options.signal);
      return new Response(new ReadableStream({ start(controller) {
        options.signal.addEventListener("abort", () => controller.error(new Error("aborted")), { once: true });
      } }));
    }
  } });
  h.select(); await h.click("Load selected zone for editing");
  await inspectClick(h, "watering_validate_draft"); await inspectClick(h, "watering_explain_saved");
  assert.equal(signals.length, 2); await h.advance(3000);
  assert.ok(signals.every(signal => signal.aborted));
  for (const key of ["watering_validate_draft", "watering_explain_saved"]) {
    assert.match(inspectionText(h, key), /unknown|watering_inspection_unavailable/);
  }
  await inspectClick(h, "watering_validate_draft"); await inspectClick(h, "watering_explain_saved");
  await vm.runInContext("leaveWatering()", h.context); await flush();
  assert.ok(signals.every(signal => signal.aborted));
  assert.equal(h.timers.some(timer => timer.active), false);
});

test("route exit invalidates an initial owner load before it can remount or start background reads", async () => {
  let release, delayed = false;
  const pending = new Promise(resolve => { release = resolve; });
  const h = await harness({ handler: async call => {
    if (delayed && call.path === "/config/owner") { await pending; return { available: true, ready: true, revision: "8" }; }
  } });
  delayed = true;
  const loading = vm.runInContext("loadWatering()", h.context); await flush();
  const calls = h.calls.length;
  await vm.runInContext("leaveWatering()", h.context);
  release(); await loading; await flush();
  assert.equal(h.calls.length, calls);
  assert.equal(h.all().some(node => node.tag === "button"), false);
  assert.equal(h.timers.some(timer => timer.active), false);
});

for (const change of ["selection", "revision", "remount", "dispose"]) {
  test("late saved explanation is discarded after " + change, async () => {
    let release, signal, revision = "7";
    const pending = new Promise(resolve => { release = resolve; });
    const h = await harness({ handler: async (call, storage, options) => {
      if (call.path === "/config/owner") return { available: true, ready: true, revision };
      if (call.path.startsWith("/config/owner/zones?")) return { revision, zones: [zone], next_offset: null };
      if (call.path.startsWith("/config/owner/explain?")) { signal = options.signal; await pending; return explanationView(); }
    } });
    h.select(); await inspectClick(h, "watering_explain_saved");
    const output = h.input(inspectionLabel(h, "watering_explain_saved"));
    if (change === "selection") { const input = h.input("Commissioned zone"); input.value = ""; input.listeners.change(); }
    if (change === "revision") { revision = "8"; await h.click("Refresh owner configuration"); }
    if (change === "remount") await vm.runInContext("loadWatering()", h.context);
    if (change === "dispose") await vm.runInContext("leaveWatering()", h.context);
    await flush(); assert.equal(signal.aborted, true);
    const text = output.textContent; release(); await flush(); assert.equal(output.textContent, text);
    assert.doesNotMatch(inspectionText(h, "watering_explain_saved"), /effective_dose_ul: 200000/);
  });
}

for (const [kind, patches] of [["validation", [{ permission: true }, { reservation: true }, { revision: "8" },
  { valid: false, reason: "invented", field: "zone", normalized_candidate: null, effective_dose_ul: null },
  { effective_dose_ul: 9007199254740992 }, { normalized_candidate: inspectionZone({ id: "2" }) },
  { normalized_candidate: inspectionZone({ max_runtime_us: 9007199254740992 }) }]],
  ["explanation", [{ permission: true }, { zone_id: "2" }, { revision: "8" }, { effective_revision: "8" },
    { effective_dose_ul: 9007199254740992 }, { recurrence_role: "future_role" },
    { classifications: { ...explanationView().classifications, presence_history: "inherited" } },
    { classifications: { ...explanationView().classifications, binding: "derived" } },
    { classifications: {} }, { zone: inspectionZone({ dose_ul: 9007199254740992 }) }]]]) {
  for (const patch of patches) test(kind + " malformed inspection remains unknown: " + JSON.stringify(patch), async () => {
    const h = await harness({ handler: call => call.path === "/config/owner/validate" ? validationView(patch) :
      call.path.startsWith("/config/owner/explain?") ? explanationView(patch) : null });
    h.select(); await h.click("Load selected zone for editing");
    const key = kind === "validation" ? "watering_validate_draft" : "watering_explain_saved";
    await inspectClick(h, key);
    assert.match(inspectionText(h, key), /unknown|watering_inspection_unavailable/);
    assert.equal(policyField(h, "dose_ul").value, zone.dose_ul);
    assert.equal(h.calls.some(c => /\/zones$|\/control\/arm|\/operations\/start/.test(c.path)), false);
  });
}

test("inspection is explicit and local draft validation shares the save serializer", async () => {
  const h = await harness();
  assert.equal(h.calls.some(c => /\/validate|\/explain/.test(c.path)), false);
  h.select(); await h.click("Load selected zone for editing");
  setPolicyField(h, "dose_ul", "01");
  await inspectClick(h, "watering_validate_draft");
  assert.equal(h.calls.some(c => c.body), false);
  assert.equal(policyField(h, "dose_ul").value, "01");
  assert.match(inspectionText(h, "watering_validate_draft"), /canonical nonnegative integer/);
  setPolicyField(h, "policy", "2"); setPolicyField(h, "dose_ul", "50000");
  setPolicyField(h, "dry_threshold_permille", "500"); setPolicyField(h, "wet_threshold_permille", "500");
  await inspectClick(h, "watering_validate_draft");
  assert.equal(h.calls.some(c => c.body), false);
  assert.match(inspectionText(h, "watering_validate_draft"), /Wet threshold/);
});

for (const failure of [400, 409, 503, "network"]) {
  test("draft inspection failure " + failure + " preserves exact draft and CAS for save", async () => {
    let revision = "7";
    const h = await harness({ handler: call => {
      if (call.path === "/config/owner") return { available: true, ready: true, revision };
      if (call.path.startsWith("/config/owner/zones?")) return { revision, zones: [zone], next_offset: null };
      if (call.path === "/config/owner/validate") {
        if (failure === "network") throw new Error("network lost");
        return { httpStatus: failure, error: "inspection_failed" };
      }
    } });
    h.select(); await h.click("Load selected zone for editing");
    setPolicyField(h, "dose_ul", "9007199254740993");
    await inspectClick(h, "watering_validate_draft");
    assert.match(inspectionText(h, "watering_validate_draft"), /unknown|watering_inspection_unavailable/);
    assert.equal(policyField(h, "dose_ul").value, "9007199254740993");
    revision = "8"; await h.click("Refresh owner configuration");
    await h.click("Save zone at loaded revision");
    const validated = h.calls.find(c => c.path === "/config/owner/validate");
    const saved = h.calls.find(c => c.path === "/config/owner/zones");
    assert.deepEqual(validated.body, saved.body);
    assert.equal(saved.body.expected_revision, "7");
    assert.equal(h.calls.some(c => /\/control\/arm|\/operations\/start|\/preview/.test(c.path)), false);
    assert.equal(h.storage.has(key), false);
  });
}

for (const kind of ["validation", "explanation"]) {
  test(kind + " deadline bounds fetch and body reads with no automatic retry", async () => {
    let signal;
    const h = await harness({ handler: (call, storage, options) => {
      if (call.path === "/config/owner/validate" || call.path.startsWith("/config/owner/explain?")) {
        signal = options.signal;
        return new Promise(() => {});
      }
    } });
    h.select(); await h.click("Load selected zone for editing");
    const key = kind === "validation" ? "watering_validate_draft" : "watering_explain_saved";
    await inspectClick(h, key); assert.ok(signal); assert.equal(signal.aborted, false);
    await h.advance(3000); assert.equal(signal.aborted, true);
    assert.match(inspectionText(h, key), /unknown|watering_inspection_unavailable/);
    await h.advance(5000);
    assert.equal(h.calls.filter(c => /\/validate|\/explain/.test(c.path)).length, 1);
    await vm.runInContext("wateringDispose()", h.context); await flush();
    assert.equal(h.timers.some(timer => timer.active), false);
  });
}

test("inspection rejects oversized and malformed JSON response streams", async () => {
  for (const text of ["x".repeat(6145), "{"]) {
    const h = await harness({ handler: call => call.path === "/config/owner/validate" ? new Response(text) : null });
    h.select(); await h.click("Load selected zone for editing");
    await inspectClick(h, "watering_validate_draft");
    // Real ReadableStream reads need an event-loop turn beyond the DOM harness microtasks.
    await new Promise(resolve => setImmediate(resolve)); await flush();
    assert.match(inspectionText(h, "watering_validate_draft"), /unknown|watering_inspection_unavailable/);
    assert.equal(policyField(h, "dose_ul").value, zone.dose_ul);
  }
});

for (const policy of [0, 1, 2]) for (const kind of [0, 1, 2, 3, 4]) {
  test("structured exact roundtrip policy=" + policy + " recurrence=" + kind, async () => {
    const saved = { ...zone, policy, recurrence: { ...recurrence, kind,
      weekday_mask: kind === 2 ? 42 : 0, n_days: kind === 3 ? 3 : 0,
      anchor_epoch: kind === 3 ? "1794787200" : "0", day_of_month: kind === 4 ? 31 : 0 },
      moisture: { ...moisture } };
    const h = await harness({ handler: call => call.path.startsWith("/config/owner/zones?") ?
      { revision: "7", zones: [{ ...saved, moisture: { ...moisture, dose_ul: "200000" } }], next_offset: null } : null });
    h.select(); await h.click("Load selected zone for editing");
    await h.click("Save zone at loaded revision");
    assert.deepEqual(h.calls.find(c => c.path === "/config/owner/zones").body, { expected_revision: "7", zone: saved });
    assert.equal(h.calls.some(c => /\/control\/arm|\/operations\/start/.test(c.path)), false);
    assert.equal(h.storage.has(key), false);
  });
}

test("all modes can be authored with structured controls and no JSON", async () => {
  const h = await harness();
  await h.click("New OFF zone template (enter commissioned device bindings)");
  for (const [name, value] of Object.entries({ pc_serial: "2147483649", vc_serial: "1", soil_serial: "1",
    plant_count: "8", policy: "2", basis: "1", dose_ul: "50000", volume_limit_ul: "1000000",
    max_runtime_us: "60000000", kind: "3", n_days: "2", anchor_epoch: "1794787200",
    hour: "9", minute: "15", window_minutes: "60", ...Object.fromEntries(Object.entries(moisture).map(([k, v]) => [k, String(v)])) })) {
    setPolicyField(h, name, value);
  }
  await h.click("Save zone at loaded revision");
  const saved = h.calls.find(c => c.path === "/config/owner/zones").body;
  assert.equal(saved.zone.id, "0"); assert.equal(saved.zone.policy, 2); assert.equal(saved.zone.plant_count, 8);
  assert.deepEqual(saved.zone.moisture, moisture); assert.equal(saved.zone.recurrence.anchor_epoch, "1794787200");
  assert.equal(h.calls.some(c => c.path === "/control/arm" || c.path === "/operations/start"), false);
});

test("wide IDs revisions volumes and epoch strings never undergo Number rounding", async () => {
  const wide = "18446744073709551614", epoch = "9007199254740993";
  const saved = { ...zone, id: wide, dose_ul: "9007199254740993", volume_limit_ul: wide,
    max_runtime_us: epoch, recurrence: { ...recurrence, kind: 3, n_days: 1, anchor_epoch: epoch } };
  const h = await harness({ handler: call => call.path === "/config/owner" ?
    { available: true, ready: true, revision: wide } : call.path.startsWith("/config/owner/zones?") ?
      { revision: wide, zones: [saved], next_offset: null } : null });
  const select = h.input("Commissioned zone"); select.value = wide; select.listeners.change();
  await h.click("Load selected zone for editing"); await h.click("Save zone at loaded revision");
  assert.deepEqual(h.calls.find(c => c.path === "/config/owner/zones").body, { expected_revision: wide, zone: saved });
  assert.equal(policyField(h, "id").readOnly, true);
});

for (const [field, value] of [["dose_ul", "18446744073709551616"], ["max_runtime_us", "9223372036854775808"],
  ["plant_count", "256"], ["pc_serial", "4294967296"], ["dose_ul", "01"], ["dose_ul", "1e3"], ["dose_ul", "-1"]]) {
  test("structured validation rejects " + field + "=" + value + " without mutation", async () => {
    const h = await harness(); h.select(); await h.click("Load selected zone for editing");
    setPolicyField(h, field, value); await h.click("Save zone at loaded revision");
    assert.equal(h.calls.some(c => c.body), false); assert.equal(policyField(h, field).value, value);
    assert.match(h.all().find(n => n.role === "alert").textContent, /canonical nonnegative integer/);
    await h.click("Abort"); assert.ok(h.calls.some(c => c.path === "/operations/abort"));
  });
}

for (const failure of ["stale", "calibration_unqualified", "io", "network"]) {
  test(failure + " zone-save failure preserves draft and its CAS base with no implicit arm or key", async () => {
    const h = await harness({ handler: call => {
      if (call.path === "/config/owner/zones") {
        if (failure === "network") throw new Error("ambiguous network failure");
        return { httpStatus: failure === "stale" ? 409 : 503, error: failure };
      }
    } });
    h.select(); await h.click("Load selected zone for editing");
    setPolicyField(h, "dose_ul", "9007199254740993");
    await h.click("Save zone at loaded revision"); await h.click("Refresh owner configuration");
    assert.equal(policyField(h, "dose_ul").value, "9007199254740993");
    assert.ok(h.all().some(n => /Draft preserved/.test(n.textContent || "")));
    assert.match(h.all().find(n => n.role === "alert").textContent, new RegExp(failure === "network" ? "ambiguous network" : failure));
    assert.equal(h.storage.has(key), false);
    assert.equal(h.calls.some(c => c.path === "/control/arm" || c.path === "/operations/start"), false);
    assert.equal(h.calls.find(c => c.path === "/config/owner/zones").body.expected_revision, "7");
  });
}

test("moisture hysteresis validation preserves draft without inferring qualification", async () => {
  const h = await harness(); h.select(); await h.click("Load selected zone for editing");
  setPolicyField(h, "policy", "2"); setPolicyField(h, "dry_threshold_permille", "500");
  setPolicyField(h, "wet_threshold_permille", "500"); await h.click("Save zone at loaded revision");
  assert.equal(h.calls.some(c => c.body), false);
  assert.match(h.all().find(n => n.role === "alert").textContent, /Wet threshold/);
  assert.ok(h.all().some(n => /never infers qualification/.test(n.textContent || "")));
});

test("advanced import rejects numeric wide values and identity changes without changing structured draft", async () => {
  const h = await harness(); h.select(); await h.click("Load selected zone for editing");
  const json = h.input("Owner zone JSON editor (IDs and volumes are decimal strings)");
  json.value = JSON.stringify({ ...zone, dose_ul: 9007199254740992 });
  await h.click("Import JSON into structured draft"); assert.equal(policyField(h, "dose_ul").value, zone.dose_ul);
  json.value = JSON.stringify({ ...zone, id: "2" });
  await h.click("Import JSON into structured draft"); assert.equal(policyField(h, "id").value, "1");
  assert.equal(h.calls.some(c => c.body), false);
});

test("saved-only preview never submits or forecasts unsaved draft and preserves exact epoch strings", async () => {
  const h = await harness({ handler: call => call.path.startsWith("/config/owner/preview?") ?
    previewView({ occurrence_utc_epoch_s: "9007199254740993", window_close_utc_epoch_s: "9007199254740994" }) : null });
  h.select(); await h.click("Load selected zone for editing"); setPolicyField(h, "hour", "11");
  await h.click("Preview saved zone");
  const preview = h.input("Preview saved zone").textContent;
  assert.match(preview, /SAVED revision preview only, not the unsaved draft and not permission/);
  assert.match(preview, /9007199254740993/); assert.equal(policyField(h, "hour").value, "11");
  assert.ok(h.calls.some(c => c.path === "/config/owner/preview?zone_id=1&expected_revision=7"));
  assert.equal(h.calls.some(c => c.body), false); assert.equal(h.storage.has(key), false);
});

for (const reason of ["invalid_clock", "off", "moisture_no_scheduled_dose", "pending_scan", "no_occurrence"]) {
  test("preview " + reason + " never manufactures UTC or scheduled moisture doses", async () => {
    const h = await harness({ handler: call => call.path.startsWith("/config/owner/preview?") ?
      previewView({ policy: reason === "moisture_no_scheduled_dose" ? 2 : 0, reason,
        occurrence_utc_epoch_s: null, window_close_utc_epoch_s: null }) : null });
    h.select(); await h.click("Preview saved zone");
    const text = h.input("Preview saved zone").textContent;
    assert.doesNotMatch(text, /Occurrence \(UTC epoch seconds\):/);
    if (reason === "invalid_clock") assert.match(text, /owner clock is invalid/);
    if (reason === "moisture_no_scheduled_dose") assert.match(text, /no dose forecast/);
    assert.equal(h.calls.some(c => c.body), false);
  });
}

test("late preview response cannot overwrite a newer request, selection or owner revision", async () => {
  let release, count = 0, revision = "7";
  const delayed = new Promise(resolve => { release = resolve; });
  const h = await harness({ handler: async call => {
    if (call.path === "/config/owner") return { available: true, ready: true, revision };
    if (call.path.startsWith("/config/owner/zones?")) return { revision, zones: [zone], next_offset: null };
    if (call.path.startsWith("/config/owner/preview?")) {
      if (++count === 1) { await delayed; return previewView(); }
      return previewView({ reason: "invalid_clock", occurrence_utc_epoch_s: null, window_close_utc_epoch_s: null });
    }
  } });
  h.select(); await h.click("Preview saved zone"); await h.click("Preview saved zone");
  assert.match(h.input("Preview saved zone").textContent, /owner clock is invalid/);
  release(); await flush(); assert.match(h.input("Preview saved zone").textContent, /owner clock is invalid/);
  revision = "8"; await h.click("Refresh owner configuration");
  assert.doesNotMatch(h.input("Preview saved zone").textContent, /owner clock is invalid|1794809700/);
});

test("a later actor refusal cannot resolve an earlier lost START response", async () => {
  let attempts = 0;
  const storage = new Map();
  const handler = call => {
    if (call.path === "/operations/start") {
      if (++attempts === 1) throw new Error("lost admitted response");
      return { httpStatus: attempts === 2 ? 409 : 400, error: "invalid_request", ready: true, durable: true };
    }
  };
  const first = await harness({ storage, handler }); first.select(); await first.click("Start now");
  const body = JSON.parse(storage.get(key)).body;
  await first.click("Retry retained START");
  assert.equal(JSON.parse(storage.get(key)).ambiguous, true);
  assert.equal(first.button("New request after terminal result or rejection").disabled, true);
  const reload = await harness({ storage, handler }); await reload.click("Retry retained START");
  assert.equal(JSON.parse(storage.get(key)).rejected, false);
  assert.deepEqual(JSON.parse(storage.get(key)).body, body);
  assert.equal(reload.button("New request after terminal result or rejection").disabled, true);
});

for (const denied of [{ httpStatus: 400, error: "http_error" },
  { httpStatus: 403, error: "untrusted_host", layer: "transport", mutation_dispatched: false },
  { httpStatus: 409, error: "invalid_state", ready: true, durable: true, layer: "transport" }]) {
  test("transport/generic refusal preserves pending identity: " + denied.httpStatus, async () => {
    const h = await harness({ handler: c => c.path === "/operations/start" ? denied : null });
    h.select(); await h.click("Start now");
    const pending = JSON.parse(h.storage.get(key));
    assert.equal(pending.in_flight, false); assert.equal(pending.ambiguous, true); assert.equal(pending.rejected, false);
    assert.equal(h.button("New request after terminal result or rejection").disabled, true);
    await h.click("Abort");
    assert.deepEqual(JSON.parse(h.storage.get(key)).body, pending.body);
  });
}

test("reload during flight stays ambiguous and an old refusal cannot overwrite it", async () => {
  let release;
  const storage = new Map();
  const first = await harness({ storage, handler: c => c.path === "/operations/start" ?
    new Promise(resolve => { release = resolve; }) : null });
  first.select(); await first.click("Start now");
  assert.equal(JSON.parse(storage.get(key)).in_flight, true);
  const body = JSON.parse(storage.get(key)).body;
  const reload = await harness({ storage, handler: c => c.path === "/operations/start" ?
    { httpStatus: 409, error: "suspended", ready: true, durable: true } : null });
  await reload.click("Retry retained START");
  const preserved = storage.get(key);
  assert.equal(JSON.parse(preserved).ambiguous, true);
  release({ httpStatus: 400, error: "invalid_request", ready: true, durable: true }); await flush();
  assert.equal(storage.get(key), preserved);
  assert.deepEqual(JSON.parse(preserved).body, body);
  assert.equal(reload.button("New request after terminal result or rejection").disabled, true);
});

test("legacy rejection metadata is not silently trusted after reload", async () => {
  const storage = new Map([[key, JSON.stringify({ authority: authorityId, rejected: true,
    body: { zone_id: "1", expected_revision: "7", idempotency_key: "1".repeat(32) } })]]);
  const h = await harness({ storage });
  assert.equal(h.button("New request after terminal result or rejection").disabled, true);
  assert.equal(h.calls.some(c => c.path === "/operations/start"), false);
});

test("qualified readback binds a lost operation ID and resolves only that retained intent", async () => {
  const storage = new Map();
  const h = await harness({ storage, handler: c => {
    if (c.path === "/operations/start") throw new Error("lost reply");
    if (c.path === "/operations?id=19") return operation({ phase: 10, outcome: 4,
      client_key: JSON.parse(storage.get(key)).body.idempotency_key });
  } });
  h.select(); await h.click("Start now");
  h.input("Selected operation ID").value = "19"; await h.click("Read operation");
  const observed = JSON.parse(storage.get(key));
  assert.equal(observed.id, "19"); assert.equal(observed.ambiguous, false);
  assert.equal(observed.terminal, true);
  assert.equal(h.button("New request after terminal result or rejection").disabled, false);
  assert.equal(h.calls.filter(c => c.path === "/operations/start").length, 1);
});

test("real server: explicit arm, retained retry/reload, selected STOP, global ABORT", {
  skip: !process.env.WATERING_SERVER, timeout: 45000,
}, async () => {
  const { spawn } = require("node:child_process");
  const { once } = require("node:events");
  const net = require("node:net");
  const port = async () => {
    const socket = net.createServer(); socket.listen(0, "127.0.0.1"); await once(socket, "listening");
    const number = socket.address().port; await new Promise(resolve => socket.close(resolve)); return number;
  };
  const wcPort = await port(), simPort = await port();
  const repo = path.resolve(__dirname, "../..");
  const directory = fs.mkdtempSync("/tmp/kilo/browser-watering-");
  const server = spawn(process.env.WATERING_SERVER, ["--wc-port", String(wcPort), "--sim-port", String(simPort),
    "--state-dir", directory, "--fixture", path.join(repo, "configs/simui_topology.json"),
    "--control-profile", path.join(repo, "configs/host-control.example.json"), "--provision-control"], { cwd: directory });
  let output = "";
  const liveViews = [];
  try {
    await new Promise((resolve, reject) => {
      const timeout = setTimeout(() => reject(new Error("server startup timed out: " + output)), 5000);
      server.stdout.on("data", data => {
        output += data;
        if (output.includes("Simulator UI + API listening on")) { clearTimeout(timeout); resolve(); }
      });
      server.stderr.on("data", data => { output += data; });
      server.once("exit", code => { clearTimeout(timeout); reject(new Error("server exited " + code + ": " + output)); });
    });
    const base = "http://127.0.0.1:" + wcPort;
    const request = async (url, body) => {
      const response = await fetch(base + "/api/v1" + url, body ? {
        method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(body),
        signal: AbortSignal.timeout(5000),
      } : { signal: AbortSignal.timeout(5000) });
      const result = await response.json(); assert.equal(response.status, 200, JSON.stringify(result)); return result;
    };
    await request("/config/owner/zones", { expected_revision: "0", zone: {
      ...zone, id: "0", pc_serial: 2147483649, soil_serial: 1, outlet: 0, network: 2, policy: 1, basis: 1,
      volume_limit_ul: "1000000", max_runtime_us: "60000000",
      recurrence: { kind: 3, weekday_mask: 0, n_days: 1, day_of_month: 0,
        anchor_epoch: String((Math.floor(Date.now() / 86400000) + 366) * 86400), hour: 0, minute: 0, window_minutes: 60 },
    } });
    const h = await harness({ liveBase: base });
    liveViews.push(h);
    // Real HTTP is asynchronous beyond microtasks, unlike the unit fake.
    const settled = async (predicate, ui = h) => {
      const until = performance.now() + 8000;
      while (!await predicate()) {
        assert.ok(performance.now() < until, "UI did not settle: " + JSON.stringify({ calls: ui.calls,
          feedback: ui.all().find(n => n.role === "alert")?.textContent }));
        await new Promise(resolve => setTimeout(resolve, 10));
      }
    };
    await settled(() => h.input("Commissioned zone").children.length === 2);
    await settled(() => h.responses.some(response => response.path === "/operations/queue" && response.status === 200));
    assert.ok(h.text().includes("Live Delivery Queue"), "real queue component must mount, not fall back silently");
    h.select(); await h.click("Load selected zone for editing"); await h.click("Save zone at loaded revision");
    await settled(() => h.all().some(n => n.role === "alert" && /Zone commit acknowledged/.test(n.textContent || "")));
    const runBeforePreview = (await request("/control/run")).run;
    const preview = await request("/config/owner/preview?zone_id=1&expected_revision=1");
    assert.equal(preview.reason, "occurrence_available");
    assert.equal(preview.revision, "1");
    assert.equal(preview.effective_revision, "1");
    assert.equal(typeof preview.occurrence_utc_epoch_s, "string");
    assert.equal(preview.permission, false);
    assert.equal(preview.eligibility_only, true);
    assert.deepEqual((await request("/control/run")).run, runBeforePreview);
    const beforeWet = await request("/budget");
    const maintenance = await request("/maintenance");
    assert.equal(maintenance.source, "owner");
    assert.equal(maintenance.read_only, true);
    for (const field of ["inventory_ul", "protected_reserve_ul", "capacity_ul", "spendable_ul"]) {
      assert.equal(maintenance.budget[field], beforeWet[field]);
    }
    for (const job of ["fill", "blowout", "load"]) {
      const refused = await fetch(base + "/api/v1/maintenance/" + job, {
        method: "POST", headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ volume_ml: 100 }), signal: AbortSignal.timeout(5000),
      });
      assert.equal(refused.status, 409);
      assert.equal((await refused.json()).error, "unsupported_in_owner_mode");
    }
    assert.deepEqual(await request("/budget"), beforeWet);
    const control = await request("/control");
    assert.equal(control.source, "owner");
    assert.equal(control.mode, "owner");
    assert.notEqual(control.state, "ready");
    const events = await fetch(base + "/api/v1/events", { signal: AbortSignal.timeout(5000) });
    const snapshot = (await events.text()).split("\n").find(line => line.startsWith("data:"));
    assert.equal(JSON.parse(snapshot.slice(5)).phase, control.phase);
    await h.click("Arm this revision");
    await settled(() => h.all().some(n => n.role === "alert" && /Arm acknowledged/.test(n.textContent || "")));
    await settled(() => !h.button("Start now").disabled);
    await h.click("Start now");
    await settled(() => !!h.input("Selected operation ID").value && !h.button("Retry retained START").disabled);
    const id = h.input("Selected operation ID").value;
    const retained = JSON.parse(h.storage.get(key));
    assert.equal(retained.body.expected_revision, "1");
    const ledger = await request("/operations/authority");
    assert.match(ledger.identity, /^[a-f0-9]{32}$/);
    assert.equal(retained.authority, ledger.identity);
    const admitted = await request("/operations?id=" + id);
    assert.equal(admitted.requested_ul, "200000");
    assert.equal(admitted.authority, retained.authority);
    assert.equal(admitted.client_key, retained.body.idempotency_key);
    const readsBeforeRetry = h.responses.filter(r => r.path === "/operations?id=" + id).length;
    await h.click("Retry retained START");
    await settled(() => h.responses.filter(r => r.path === "/operations/start").length === 2 &&
      h.responses.filter(r => r.path === "/operations?id=" + id).length > readsBeforeRetry &&
      !h.button("Retry retained START").disabled);
    const retried = h.responses.filter(r => r.path === "/operations/start")[1];
    assert.deepEqual(retried.body, retained.body);
    assert.equal(retried.result.id, id);
    assert.equal(retried.result.duplicate, true);
    assert.equal(retried.result.new_admission, false);
    assert.equal(h.input("Selected operation ID").value, id);
    const reloaded = await harness({ storage: h.storage, liveBase: base });
    liveViews.push(reloaded);
    assert.equal(reloaded.input("Selected operation ID").value, id);
    assert.equal(reloaded.button("Start now").disabled, true);
    await settled(() => reloaded.responses.some(r => r.path === "/operations?id=" + id), reloaded);
    assert.equal(reloaded.calls.some(c => c.path === "/operations/start"), false, "reload must not replay START automatically");
    const readsBeforeReloadRetry = reloaded.responses.filter(r => r.path === "/operations?id=" + id).length;
    await reloaded.click("Retry retained START");
    await settled(() => reloaded.responses.some(r => r.path === "/operations/start") &&
      reloaded.responses.filter(r => r.path === "/operations?id=" + id).length > readsBeforeReloadRetry &&
      !reloaded.button("Retry retained START").disabled, reloaded);
    const reloadRetry = reloaded.responses.find(r => r.path === "/operations/start");
    assert.deepEqual(reloadRetry.body, retained.body);
    assert.equal(reloadRetry.result.id, id);
    assert.equal(reloadRetry.result.duplicate, true);
    assert.equal(reloadRetry.result.new_admission, false);
    await settled(async () => (await request("/control")).pump?.running, reloaded);
    await reloaded.click("Stop");
    await settled(() => reloaded.responses.some(r => r.path === "/operations/stop") &&
      reloaded.all().some(n => n.role === "alert" && /STOP requested/.test(n.textContent || "")), reloaded);
    assert.equal(reloaded.responses.find(r => r.path === "/operations/stop").result.completion, "pending");
    await reloaded.click("Abort");
    await settled(() => reloaded.responses.some(r => r.path === "/operations/abort") &&
      reloaded.all().some(n => n.role === "alert" && /Global ABORT requested|HTTP/.test(n.textContent || "")), reloaded);
    assert.match(reloaded.all().find(n => n.role === "alert").textContent, /Global ABORT requested/);
    const aborted = reloaded.responses.find(r => r.path === "/operations/abort");
    assert.equal(aborted.status, 200);
    assert.deepEqual(aborted.body, {});
    assert.equal(aborted.result.abort_requested, true);
    assert.equal(aborted.result.completion, "pending");
    assert.equal(aborted.result.control_suspended, true);
    assert.equal(aborted.result.durable_result, 0);
    const result = await request("/operations?id=" + id);
    assert.notEqual(result.outcome, 1, "interrupted operation must not report success");
    assert.equal(reloaded.calls.some(c => /arm|resume|revoke|clear/.test(c.path)), false);
    vm.runInContext("wateringDispose()", reloaded.context);
    vm.runInContext(fs.readFileSync(path.join(__dirname, "..", "js", "sections/history.js"), "utf8"), reloaded.context);
    await vm.runInContext("loadHistory()", reloaded.context);
    const historyText = reloaded.all().map(n => n.textContent).join("\n");
    assert.match(historyText, /Recent owner operations/);
    assert.match(historyText, /not complete lifetime history/);
    assert.match(historyText, /not per-plant delivery receipts/);
    assert.match(historyText, new RegExp(id));
    assert.equal(reloaded.calls.some(c => c.path.startsWith("/operations/history?offset=0")), true);
    assert.equal(reloaded.calls.some(c => c.path.startsWith("/history/usage")), false);
    const mutations = reloaded.calls.filter(c => c.body).length;
    await reloaded.button("Prepare recent JSON").listeners.click();
    const download = reloaded.all().find(n => n.tag === "a" && n.hidden === false);
    assert.ok(download, "complete real owner snapshot must offer a download");
    const exported = await (await fetch(download.href)).json();
    assert.equal(exported.source, "owner"); assert.equal(exported.complete_history, false);
    assert.equal(exported.authority, aborted.result.authority || result.authority);
    assert.ok(exported.entries.some(entry => entry.id === id));
    assert.equal(exported.exported_count, exported.entries.length);
    assert.equal(exported.time_basis, "per_operation_monotonic_us_not_utc");
    assert.equal(reloaded.calls.filter(c => c.body).length, mutations);
    vm.runInContext("leaveHistory()", reloaded.context);
  } finally {
    for (const ui of liveViews) vm.runInContext("wateringDispose()", ui.context);
    server.kill("SIGTERM");
    if (server.exitCode === null) await once(server, "exit");
    fs.rmSync(directory, { recursive: true, force: true });
  }
});
