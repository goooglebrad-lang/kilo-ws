const { test } = require("node:test");
const assert = require("node:assert/strict");
const vm = require("node:vm");
const fs = require("node:fs");
const path = require("node:path");
class Element {
  constructor(tag) { this.tag = tag; this.children = []; this.listeners = {}; this.textContent = ""; this.value = ""; }
  appendChild(child) { this.children.push(child); return child; }
  setAttribute(key, value) { this[key] = value; }
  removeAttribute(key) { delete this[key]; }
  addEventListener(name, fn) { this.listeners[name] = fn; }
  set innerHTML(value) { this.children = []; }
  get innerHTML() { return ""; }
}
const authority = "a".repeat(32), generation = "1".repeat(64);
function record(id, patch = {}) {
  return { id: String(id), zone_id: "9007199254740993", phase: 10, outcome: 4, trigger: 2,
    rejection: 0, effective_revision: "4", isolation_quality: 0,
    requested_ul: "9007199254740995", reserved_ul: "9007199254740995", common_meter_ul: null,
    estimated_destination_ul: "1", uncertain_ul: "0", accepted_us: "10", started_us: null, finished_us: "20", ...patch };
}
function page(offset = 0, patch = {}) {
  const entries = Array.from({ length: Math.min(4, 6 - offset) }, (_, i) => record(20 - offset - i));
  return { source: "owner", read_only: true, complete_history: false, coverage: "recent_owner_projection",
    authority, generation, total_projected: 6, offset, retained_highwater_id: "20", entries,
    next_offset: offset + entries.length < 6 ? offset + entries.length : null, ...patch };
}
function budget(patch = {}) {
  return { source: "durable_ledger", authority, ready: true, durable: true,
    inventory_ul: "9007199254740993", capacity_ul: "18446744073709551615", protected_reserve_ul: "1",
    lifetime_conservative_charge_ul: "9007199254740995", tank_known: true, uncertain: false,
    lifetime_charge_saturated: false, ...patch };
}
function retained(id, patch = {}) {
  return { ...record(id), authority, read_only: true, permission: false, complete_history: false,
    lookup_scope: "retained_journal", time_basis: "per_operation_monotonic_us_not_utc",
    ready: false, durable: true, new_admission: false, duplicate: false, effective_revision: "4", ...patch };
}
const flush = async () => { for (let i = 0; i < 30; ++i) await Promise.resolve(); };
async function harness(handler, { awaitLoad = true } = {}) {
  const root = new Element("div"), calls = [], blobs = new Map(), revoked = [];
  let urlId = 0;
  const context = vm.createContext({ console, AbortController, setTimeout, clearTimeout, Blob,
    URL: { createObjectURL: blob => { const url = "blob:test/" + ++urlId; blobs.set(url, blob); return url; },
      revokeObjectURL: url => { revoked.push(url); blobs.delete(url); } },
    document: { createElement: tag => new Element(tag), getElementById: () => root },
    renderChart: () => {}, formatTs: () => { throw new Error("Owner monotonic timestamps must not be calendar dates"); },
    renderLogList: () => {},
    fetch: async (url, options = {}) => {
      const call = { path: url.replace("/api/v1", ""), options }; calls.push(call);
      let data = handler && await handler(call);
      if (data === undefined) data = call.path === "/config/owner" ? { available: true } :
        call.path === "/budget" ? budget() : call.path === "/operations/authority" ? { identity: authority, retained_lookup: true } :
          call.path.startsWith("/operations/history") ? page(0) :
          { buckets: [], entries: [], zones: [] };
      return { ok: !data.httpStatus, status: data.httpStatus || 200, json: async () => data };
    },
  });
  for (const file of ["i18n.js", "api.js", "sections/history.js"])
    vm.runInContext(fs.readFileSync(path.join(__dirname, "..", "js", file), "utf8"), context, { filename: file });
  const loading = vm.runInContext("loadHistory()", context);
  if (awaitLoad) await loading;
  await flush();
  const all = () => { const nodes = []; const visit = n => { nodes.push(n); n.children.forEach(visit); }; visit(root); return nodes; };
  const button = label => all().find(n => n.tag === "button" && n.textContent === label);
  return { calls, context, all, button, blobs, revoked, loading, text: () => all().map(n => n.textContent).join("\n"),
    download: () => all().find(n => n.tag === "a" && n.hidden === false),
    lookupResult: () => all().find(n => n.id === "owner-history-lookup-result"),
    lookup: async id => {
      const input = all().find(n => n.id === "owner-history-lookup-id"); input.value = id; input.listeners.input();
      const b = button("Read retained operation"), form = all().find(n => n.tag === "form" && n.children.includes(b));
      await form.listeners.submit({ preventDefault() {} }); await flush();
    },
    click: async label => { const b = button(label); assert.ok(b && !b.disabled, label); await b.listeners.click(); await flush(); } };
}
test("owner history preserves exact quantities, explicit unknowns and incomplete coverage", async () => {
  const h = await harness();
  assert.match(h.text(), /9007199254740995 uL/);
  assert.match(h.text(), /18446744073709551615 uL/);
  assert.match(h.text(), /Unknown/); assert.match(h.text(), /0 uL/);
  assert.match(h.text(), /not complete lifetime history/);
  assert.match(h.text(), /not per-plant delivery receipts/);
  assert.match(h.text(), /not measured lifetime consumption/);
  assert.match(h.text(), /Terminal \/ Uncertain/);
  assert.equal(h.calls.some(c => c.path.startsWith("/history/")), false);
  assert.equal(h.calls.some(c => c.options.method), false);
});
test("load more pins generation and appends only descending rows", async () => {
  const h = await harness(c => c.path.includes("offset=4") ? page(4) : undefined);
  await h.click("Load more retained operations");
  assert.equal(h.calls.at(-1).path, "/operations/history?offset=4&generation=" + generation);
  assert.match(h.text(), /6 \/ 6/);
  assert.equal(h.button("Load more retained operations").disabled, true);
});
test("snapshot conflict discards earlier rows and requires explicit refresh", async () => {
  const h = await harness(c => c.path.includes("offset=4") ? { httpStatus: 409, error: "snapshot_changed" } : undefined);
  await h.click("Load more retained operations");
  assert.match(h.text(), /Previous pages were discarded/);
  assert.doesNotMatch(h.text(), /9007199254740995 uL\n9007199254740995 uL/);
  assert.equal(h.all().filter(n => n.tag === "tbody").at(-1).children.length, 0);
  assert.equal(h.button("Load more retained operations").disabled, true);
  await h.click("Refresh retained history");
  assert.match(h.text(), /4 \/ 6/);
});
for (const [name, patch] of [["authority", { authority: "b".repeat(32) }],
  ["generation", { generation: "2".repeat(64) }], ["duplicate ID", { entries: [record(17), record(16)] }],
  ["coverage", { complete_history: true }]]) {
  test("continuation rejects changed " + name, async () => {
    const h = await harness(c => c.path.includes("offset=4") ? page(4, patch) : undefined);
    await h.click("Load more retained operations");
    assert.match(h.text(), /Owner evidence unavailable/);
    assert.equal(h.button("Load more retained operations").disabled, true);
    assert.equal(h.all().filter(n => n.tag === "tbody").at(-1).children.length, 0);
  });
}
test("budget failure does not hide independently readable retained outcomes", async () => {
  const h = await harness(c => c.path === "/budget" ? { httpStatus: 503, error: "budget_unavailable" } : undefined);
  assert.match(h.text(), /4 \/ 6/); assert.match(h.text(), /budget_unavailable/);
});
test("unknown ledger and saturated conservative charge are not converted into receipts", async () => {
  const h = await harness(c => c.path === "/budget" ? budget({ inventory_ul: null, tank_known: false, uncertain: true, lifetime_charge_saturated: true }) : undefined);
  assert.match(h.text(), /Inventory known\nfalse/);
  assert.match(h.text(), /Uncertain\ntrue/);
  assert.match(h.text(), /Charge saturated\ntrue/);
});
test("empty projection is not represented as complete lifetime history", async () => {
  const h = await harness(c => c.path.startsWith("/operations/history") ? page(0, {
    total_projected: 0, retained_highwater_id: "0", entries: [], next_offset: null }) : undefined);
  assert.match(h.text(), /0 \/ 0/); assert.match(h.text(), /Older records may remain/);
});
test("foreign or missing budget provenance never supplies a different owner's inventory", async () => {
  for (const bad of ["b".repeat(32), null, undefined]) {
    const h = await harness(c => c.path === "/budget" ? budget({ authority: bad, inventory_ul: "777" }) : undefined);
    assert.match(h.text(), /Shared ledger evidence unavailable/);
    assert.doesNotMatch(h.text(), /777 uL/);
    assert.match(h.text(), /4 \/ 6/);
  }
});
test("an explicitly unattached owner preserves legacy history routes", async () => {
  const h = await harness(c => c.path === "/config/owner" ? { available: false } : undefined);
  assert.equal(h.calls.some(c => c.path.startsWith("/history/usage")), true);
  assert.equal(h.calls.some(c => c.path.startsWith("/operations/history")), false);
});
test("owner discovery failure never falls back to legacy usage or logs", async () => {
  const h = await harness(c => c.path === "/config/owner" ? { httpStatus: 503, error: "unavailable" } : undefined);
  assert.equal(h.calls.length, 1); assert.match(h.text(), /unavailable/);
});
test("unknown volume missing from a malformed record is unavailable, not zero", async () => {
  const h = await harness(c => c.path.startsWith("/operations/history") ? page(0, {
    entries: [record(20, { common_meter_ul: undefined }), record(19), record(18), record(17)] }) : undefined);
  assert.match(h.text(), /Invalid owner operation record/);
  assert.equal(h.all().filter(n => n.tag === "tbody").at(-1).children.length, 0);
});
test("late page responses cannot overwrite a newer loaded history view", async () => {
  let reads = 0, release;
  const h = await harness(c => {
    if (!c.path.startsWith("/operations/history")) return undefined;
    if (++reads === 2) return new Promise(resolve => { release = resolve; });
    return page();
  });
  const old = vm.runInContext("loadHistory()", h.context); await flush();
  await vm.runInContext("loadHistory()", h.context);
  release({ httpStatus: 503, error: "old_response" }); await old;
  assert.match(h.text(), /4 \/ 6/); assert.doesNotMatch(h.text(), /old_response/);
});

test("JSON export assembles all pinned pages and preserves wide strings, unknowns and qualification", async () => {
  const h = await harness(c => c.path.includes("offset=4") ? page(4) : undefined);
  assert.equal(h.blobs.size, 0);
  await h.click("Prepare recent JSON");
  const link = h.download(); assert.ok(link); assert.match(link.download, /^recent-owner-operations-.*\.json$/);
  const exported = JSON.parse(await h.blobs.get(link.href).text());
  assert.equal(exported.schema, "irr.owner.recent-operations.export.v1");
  assert.equal(exported.coverage, "recent_owner_projection"); assert.equal(exported.complete_history, false);
  assert.equal(exported.authority, authority); assert.equal(exported.generation, generation);
  assert.equal(exported.time_basis, "per_operation_monotonic_us_not_utc"); assert.equal(exported.volume_unit, "uL");
  assert.equal(exported.exported_count, 6); assert.equal(exported.total_projected, 6);
  assert.deepEqual(exported.entries.map(e => e.id), ["20", "19", "18", "17", "16", "15"]);
  assert.equal(exported.entries[0].requested_ul, "9007199254740995");
  assert.equal(exported.entries[0].common_meter_ul, null); assert.equal(exported.entries[0].uncertain_ul, "0");
  assert.equal(exported.entries[0].started_us, null);
  assert.deepEqual(h.calls.filter(c => c.path.startsWith("/operations/history")).slice(-2).map(c => c.path),
    ["/operations/history?offset=0&generation=" + generation, "/operations/history?offset=4&generation=" + generation]);
  assert.equal(h.calls.some(c => c.options.method || c.path.startsWith("/history/export")), false);
});

test("CSV export embeds incomplete coverage and uses empty unknowns, not invented zero/date values", async () => {
  const h = await harness(c => c.path.includes("offset=4") ? page(4) : undefined);
  await h.click("Prepare recent CSV");
  const text = await h.blobs.get(h.download().href).text();
  assert.match(text, /"# complete_history","false"\r\n/);
  assert.match(text, /"# measurement_scope","common_meter_not_destination_receipt"/);
  assert.match(text, /"# exported_count","6"/);
  assert.match(text, /"9007199254740995","9007199254740995",,"1","0","10",,"20"/);
  assert.match(text, /"# time_basis","per_operation_monotonic_us_not_utc"/);
  assert.equal(text.includes("undefined"), false); assert.equal(text.includes("null"), false);
});

test("empty snapshot export still carries explicit incomplete coverage and zero exported count", async () => {
  const h = await harness(c => c.path.startsWith("/operations/history") ? page(0, {
    total_projected: 0, retained_highwater_id: "0", entries: [], next_offset: null }) : undefined);
  await h.click("Prepare recent JSON");
  const data = JSON.parse(await h.blobs.get(h.download().href).text());
  assert.equal(data.exported_count, 0); assert.deepEqual(data.entries, []); assert.equal(data.complete_history, false);
});

for (const [name, bad] of [["conflict", { httpStatus: 409, error: "snapshot_changed" }],
  ["failed page", { httpStatus: 503, error: "offline" }], ["authority", page(4, { authority: "b".repeat(32) })],
  ["highwater", page(4, { retained_highwater_id: "21" })],
  ["duplicate", page(4, { entries: [record(17), record(16)] })],
  ["timestamp", page(4, { entries: [record(16, { started_us: 1 }), record(15)] })]]) {
  test("export discards the entire download on " + name, async () => {
    const h = await harness(c => c.path.includes("offset=4") ? bad : undefined);
    await h.click("Prepare recent JSON");
    assert.equal(h.blobs.size, 0); assert.equal(h.download(), undefined);
    assert.equal(h.button("Prepare recent JSON").disabled, true);
    assert.equal(h.all().filter(n => n.tag === "tbody").at(-1).children.length, 0);
  });
}

test("refresh cancels an outstanding export and late responses cannot create a stale download", async () => {
  let release;
  const h = await harness(c => c.path.includes("offset=4") ? new Promise(resolve => { release = resolve; }) : undefined);
  const old = h.button("Prepare recent JSON").listeners.click(); await flush();
  const active = h.calls.at(-1).options.signal; assert.equal(active.aborted, false);
  await h.click("Refresh retained history"); assert.equal(active.aborted, true);
  release(page(4)); await old;
  assert.equal(h.blobs.size, 0); assert.equal(h.download(), undefined); assert.match(h.text(), /4 \/ 6/);
});

test("navigation disposes in-flight exports and revokes already prepared object URLs", async () => {
  const h = await harness(c => c.path.includes("offset=4") ? page(4) : undefined);
  await h.click("Prepare recent JSON"); const url = h.download().href;
  h.context.leaveHistory();
  assert.deepEqual(h.revoked, [url]); assert.equal(h.blobs.size, 0); assert.equal(h.download(), undefined);
  let release;
  const other = await harness(c => c.path.includes("offset=4") ? new Promise(resolve => { release = resolve; }) : undefined);
  const old = other.button("Prepare recent JSON").listeners.click(); await flush();
  other.context.leaveHistory(); release(page(4)); await old;
  assert.equal(other.blobs.size, 0); assert.equal(other.download(), undefined);
});

test("each new export replaces and revokes the previous prepared snapshot", async () => {
  const h = await harness(c => c.path.includes("offset=4") ? page(4) : undefined);
  await h.click("Prepare recent JSON"); const first = h.download().href;
  await h.click("Prepare recent CSV");
  assert.deepEqual(h.revoked, [first]); assert.equal(h.blobs.size, 1);
  assert.notEqual(h.download().href, first);
});

test("oversized claimed projections are rejected instead of creating an unbounded export", async () => {
  const h = await harness(c => c.path.startsWith("/operations/history") ? page(0, { total_projected: 9 }) : undefined);
  assert.equal(h.button("Prepare recent JSON").disabled, true); assert.equal(h.blobs.size, 0);
});

test("preparing an export while the initial budget read is pending still completes the ledger view", async () => {
  let release, reads = 0;
  const h = await harness(c => {
    if (c.path.includes("offset=4")) return page(4);
    if (c.path === "/budget") return ++reads === 1 ? new Promise(resolve => { release = resolve; }) : budget({ inventory_ul: "777" });
  }, { awaitLoad: false });
  await h.click("Prepare recent JSON");
  assert.ok(h.download()); assert.match(h.text(), /777 uL/);
  release(budget({ inventory_ul: "888" })); await h.loading;
  assert.doesNotMatch(h.text(), /888 uL/); assert.match(h.text(), /777 uL/);
});

function usage(start = null, end = null, patch = {}) {
  return { total_ml: 300, count: 2, min_ml: 100, max_ml: 200, mean_ml: 150,
    range: { start, end, semantics: "[start,end)", applied: start !== null || end !== null },
    coverage: { source: "hot", source_policy: "hot_only", retained_count: 6, capacity: 64,
      evictions: 0, gaps: 0, unreadable_count: 0, watering_count: 5, unknown_time_count: 2,
      invalid_sample_count: 1, unknown_time_policy: start !== null || end !== null ? "excluded" : "included_legacy_no_range",
      complete: false, qualification: "retained_only", aggregation: "legacy_watering_scalar", owner_ledger: false, per_zone: false },
    ...patch };
}
async function usageHarness(handler) {
  const h = await harness(c => {
    if (c.path === "/config/owner") return { available: false };
    const result = handler && handler(c);
    if (result !== undefined) return result;
    if (c.path.startsWith("/history/usage")) {
      const q = new URL(c.path, "http://example.test").searchParams;
      return usage(q.has("start") ? Number(q.get("start")) : null, q.has("end") ? Number(q.get("end")) : null);
    }
  });
  h.submitUsage = (start, end) => {
    const form = h.all().find(n => n.tag === "form" && n.children.some(child => child.input && child.input.id === "usage-start"));
    h.all().find(n => n.id === "usage-start").value = start;
    h.all().find(n => n.id === "usage-end").value = end;
    return form.listeners.submit({ preventDefault() {} });
  };
  return h;
}

test("legacy usage has a separate exact range, source coverage and unknown-time policy", async () => {
  const h = await usageHarness();
  assert.match(h.text(), /not verified consumption/); assert.match(h.text(), /included_legacy_no_range/);
  await h.submitUsage("100", "200");
  assert.equal(h.calls.at(-1).path, "/history/usage?start=100&end=200");
  assert.match(h.text(), /100 \/ 200/); assert.match(h.text(), /hot_only/); assert.match(h.text(), /excluded/);
  assert.match(h.text(), /Complete history\nfalse/);
  assert.equal(h.calls.some(c => c.options.method), false);
  await h.click("All retained scalars (no UTC filter)");
  assert.equal(h.calls.at(-1).path, "/history/usage"); assert.match(h.text(), /included_legacy_no_range/);
});

test("usage supports one-sided and signed UTC bounds without sharing the chart range", async () => {
  const h = await usageHarness();
  await h.submitUsage("", "200"); assert.equal(h.calls.at(-1).path, "/history/usage?end=200");
  await h.submitUsage("-10", "0"); assert.equal(h.calls.at(-1).path, "/history/usage?start=-10&end=0");
  await h.submitUsage("100", ""); assert.equal(h.calls.at(-1).path, "/history/usage?start=100");
});

test("invalid usage ranges are refused locally before any query", async () => {
  for (const [start, end] of [["200", "100"], ["1e2", "200"], ["01", "200"], ["-0", "200"],
    ["+1", "200"], [" 1", "200"], ["9007199254740992", ""]]) {
    const h = await usageHarness(), count = h.calls.length;
    await h.submitUsage(start, end);
    assert.equal(h.calls.length, count); assert.match(h.text(), /canonical safe-integer/);
  }
});

test("empty usage range retains gaps and uncertainty evidence rather than claiming lifetime zero", async () => {
  const h = await usageHarness(c => c.path.includes("start=100") ? usage(100, 100, { total_ml: 0, count: 0,
    min_ml: 0, max_ml: 0, mean_ml: 0, coverage: { ...usage(100, 100).coverage, gaps: 2, evictions: 10 } }) : undefined);
  await h.submitUsage("100", "100");
  assert.match(h.text(), /0 ml/); assert.match(h.text(), /Recorded gaps\n2/);
  assert.match(h.text(), /does not prove zero lifetime use/); assert.match(h.text(), /Complete history\nfalse/);
});

test("usage rejects mismatched ranges, misleading sources, missing coverage and unsafe numbers", async () => {
  for (const data of [usage(100, 201), usage(100, 200, { coverage: null }),
    usage(100, 200, { coverage: { ...usage(100, 200).coverage, complete: true } }),
    usage(100, 200, { coverage: { ...usage(100, 200).coverage, source: "sd" } }),
    usage(100, 200, { coverage: { ...usage(100, 200).coverage, owner_ledger: true } }),
    usage(100, 200, { total_ml: 9007199254740992 })]) {
    const h = await usageHarness(c => c.path.includes("start=100") ? data : undefined);
    await h.submitUsage("100", "200"); assert.match(h.text(), /Invalid, mismatched or unsafe usage evidence/);
    assert.doesNotMatch(h.text(), /300 ml/);
  }
});

test("late or disposed usage responses cannot replace a newer selected range", async () => {
  let release;
  const h = await usageHarness(c => c.path.includes("start=100") ? new Promise(resolve => { release = resolve; }) : undefined);
  const old = h.submitUsage("100", "200"); await flush(); const signal = h.calls.at(-1).options.signal;
  await h.submitUsage("300", "400"); assert.equal(signal.aborted, true);
  release(usage(100, 200)); await old;
  assert.match(h.text(), /300 \/ 400/); assert.doesNotMatch(h.text(), /100 \/ 200/);
  const hidden = h.submitUsage("100", "200"); await flush();
  h.context.leaveHistory(); release(usage(100, 200)); await hidden;
  assert.doesNotMatch(h.text(), /100 \/ 200/);
});

test("retained lookup reads beyond recent pages without changing recent coverage or exports", async () => {
  const h = await harness(c => c.path === "/operations?id=1" ? retained(1) :
    c.path.includes("offset=4") ? page(4) : undefined);
  await h.lookup("1");
  assert.match(h.lookupResult().children.map(n => n.children.map(c => c.textContent).join(" ")).join(" "), /Operation ID 1/);
  assert.match(h.text(), /9007199254740995 uL/); assert.match(h.text(), /Uncertain/);
  assert.match(h.text(), /not live queue state/);
  assert.deepEqual(h.calls.slice(-3).map(c => c.path), ["/operations/authority", "/operations?id=1", "/operations/authority"]);
  assert.match(h.text(), /4 \/ 6/);
  await h.click("Prepare recent JSON");
  const data = JSON.parse(await h.blobs.get(h.download().href).text());
  assert.equal(data.entries.length, 6); assert.equal(data.entries.some(e => e.id === "1"), false);
  assert.equal(h.calls.some(c => c.options.method), false);
});

test("lookup preserves maximum-width identity, quantities, zero and unknown timestamps", async () => {
  const id = "18446744073709551615";
  const h = await harness(c => c.path === "/operations?id=" + id ? retained(id, {
    common_meter_ul: "0", estimated_destination_ul: null, accepted_us: "9223372036854775806", started_us: null }) : undefined);
  await h.lookup(id);
  assert.match(h.text(), /18446744073709551615/); assert.match(h.text(), /9223372036854775806/);
  assert.match(h.text(), /0 uL/); assert.match(h.text(), /Unknown/);
  assert.equal(h.calls.some(c => c.path === "/operations?id=" + Number(id)), false);
});

test("only typed verified absence is shown as not retained", async () => {
  const h = await harness(c => c.path.startsWith("/operations?id=") ?
    { httpStatus: 404, error: "not_retained", ready: false, durable: true } : undefined);
  await h.lookup("99");
  assert.match(h.text(), /Not found in this owner's verified retained journal/);
  assert.match(h.text(), /does not prove that the operation never existed/);
  assert.equal(h.lookupResult().children.length, 0);
  assert.equal(h.calls.at(-1).path, "/operations/authority");
});

for (const error of ["storage_failure", "corrupt_storage", "identity_unavailable", "lookup_unavailable"]) {
  test("lookup " + error + " remains unavailable, never absence or zero delivery", async () => {
    const h = await harness(c => c.path.startsWith("/operations?id=") ? { httpStatus: 503, error } : undefined);
    await h.lookup("1");
    assert.match(h.text(), /Retained lookup unavailable; absence and delivery outcome are unknown/);
    assert.doesNotMatch(h.text(), /Not found in this owner's verified retained journal/);
    assert.equal(h.lookupResult().children.length, 0);
  });
}

test("untyped identity and unrelated 404 responses cannot prove absence", async () => {
  const legacy = await harness(c => c.path === "/operations/authority" ? { identity: authority } : undefined);
  await legacy.lookup("1"); assert.equal(legacy.calls.some(c => c.path.startsWith("/operations?id=")), false);
  assert.match(legacy.text(), /Retained lookup unavailable/);
  const wrong404 = await harness(c => c.path.startsWith("/operations?id=") ?
    { httpStatus: 404, error: "not_active", ready: true, durable: true } : undefined);
  await wrong404.lookup("1");
  assert.match(wrong404.text(), /Retained lookup unavailable/);
  assert.doesNotMatch(wrong404.text(), /Not found in this owner's verified retained journal/);
});

test("invalid lookup IDs are refused without any network request", async () => {
  const h = await harness();
  for (const id of ["", "0", "01", "-1", "+1", "1e2", "1.0", " 1", "1&x=2", "18446744073709551616"]) {
    const before = h.calls.length; await h.lookup(id);
    assert.equal(h.calls.length, before); assert.match(h.text(), /canonical nonzero uint64/);
  }
});

test("wrong IDs, invalid numbers and mismatched permission/coverage cannot become lookup evidence", async () => {
  for (const patch of [{ id: "2" }, { authority: "b".repeat(32) }, { read_only: false }, { permission: true },
    { complete_history: true }, { lookup_scope: "legacy_unspecified" }, { requested_ul: 9007199254740992 },
    { started_us: "-1" }, { effective_revision: "4294967296" }, { new_admission: true }]) {
    const h = await harness(c => c.path.startsWith("/operations?id=") ? retained(1, patch) : undefined);
    await h.lookup("1"); assert.equal(h.lookupResult().children.length, 0);
    assert.match(h.text(), /Invalid or mismatched retained-operation evidence/);
  }
});

test("authority changes reject successful and absent lookup observations", async () => {
  for (const missing of [false, true]) {
    let identities = 0;
    const h = await harness(c => c.path === "/operations/authority" ? {
      identity: ++identities === 1 ? authority : "b".repeat(32), retained_lookup: true } :
      c.path.startsWith("/operations?id=") ? missing ? { httpStatus: 404, error: "not_retained", ready: false, durable: true } : retained(1) : undefined);
    await h.lookup("1"); assert.match(h.text(), /Owner identity changed/);
    assert.equal(h.lookupResult().children.length, 0);
    assert.doesNotMatch(h.text(), /Not found in this owner's verified retained journal/);
  }
});

test("changed input, recent refresh and disposal discard a pending lookup", async () => {
  for (const action of ["edit", "refresh", "leave"]) {
    let release;
    const h = await harness(c => c.path.startsWith("/operations?id=") ? new Promise(resolve => { release = resolve; }) : undefined);
    const old = h.lookup("1"); await flush();
    const signal = h.calls.at(-1).options.signal;
    if (action === "edit") {
      const input = h.all().find(n => n.id === "owner-history-lookup-id"); input.value = "2"; input.listeners.input();
    } else if (action === "refresh") await h.click("Refresh retained history");
    else h.context.leaveHistory();
    assert.equal(signal.aborted, true);
    release(retained(1)); await old;
    assert.equal(h.lookupResult().children.length, 0);
    assert.doesNotMatch(h.text(), /Retained operation observation read/);
  }
});

test("new exports do not invalidate an independent pending lookup or inject its record", async () => {
  let release;
  const h = await harness(c => c.path.startsWith("/operations?id=") ? new Promise(resolve => { release = resolve; }) :
    c.path.includes("offset=4") ? page(4) : undefined);
  const lookup = h.lookup("1"); await flush();
  await h.click("Prepare recent JSON");
  release(retained(1)); await lookup;
  assert.match(h.text(), /Retained operation observation read/);
  const file = JSON.parse(await h.blobs.get(h.download().href).text());
  assert.equal(file.exported_count, 6); assert.equal(file.entries.some(e => e.id === "1"), false);
});

test("hidden lookup acquisition cannot follow up or publish after a visible request", async () => {
  let release;
  const h = await harness(c => c.path.startsWith("/operations?id=") ? new Promise(resolve => { release = resolve; }) : undefined);
  const lookup = h.lookup("1"); await flush();
  const before = h.calls.length; h.context.document.hidden = true;
  release(retained(1)); await lookup;
  assert.equal(h.calls.length, before); assert.equal(h.lookupResult().children.length, 0);
  assert.match(h.text(), /Retained lookup unavailable/);
  h.context.document.hidden = false;
  assert.equal(h.button("Read retained operation").disabled, false);
});

const rejectionLabels = ["None recorded", "Invalid target", "Configuration revision mismatch", "Not ready",
  "Missing capability", "Outside eligible window", "Budget unavailable", "Scope conflict", "Duplicate request",
  "Storage failure", "Queue or ledger full", "Expired", "Suspended"];
const isolationLabels = ["No isolation evidence", "Electrical evidence only (not hydraulic isolation or mechanical closure)",
  "Hydraulic isolation evidence", "Mechanical isolation evidence"];
const singlePage = entry => page(0, { total_projected: 1, retained_highwater_id: entry.id,
  entries: [entry], next_offset: null });

test("every recorded rejection and isolation class has recent/retained parity without inferring closure", async () => {
  for (let rejection = 0; rejection <= 12; ++rejection) {
    for (let isolation_quality = 0; isolation_quality <= 3; ++isolation_quality) {
      const effective_revision = rejection % 2 ? "4294967295" : "0";
      const entry = record("18446744073709551615", { rejection, isolation_quality, effective_revision });
      const h = await harness(c => c.path.startsWith("/operations/history") ? singlePage(entry) :
        c.path.startsWith("/operations?id=") ? retained(entry.id, entry) : undefined);
      const cells = h.all().find(n => n.tag === "tbody").children[0].children.map(n => n.textContent);
      assert.deepEqual(cells.slice(4, 7), [rejectionLabels[rejection], effective_revision, isolationLabels[isolation_quality]]);
      await h.lookup(entry.id);
      const detail = h.lookupResult().children[0].children;
      const value = label => detail[detail.findIndex(n => n.tag === "dt" && n.textContent === label) + 1].textContent;
      assert.equal(value("Recorded rejection"), cells[4]);
      assert.equal(value("Effective revision"), cells[5]);
      assert.equal(value("Recorded isolation evidence"), cells[6]);
      assert.match(h.text(), /Electrical evidence does not prove hydraulic isolation or mechanical closure/);
      assert.match(h.text(), /Terminal \/ Uncertain/);
      assert.equal(h.calls.some(c => c.options.method), false);
    }
  }
});

const malformedEvidence = [
  ...[undefined, null, "0", false, -1, 13, 1.5].map(rejection => ({ rejection })),
  ...[undefined, null, "0", false, -1, 4, 1.5, 255].map(isolation_quality => ({ isolation_quality })),
  ...[undefined, null, 0, 4294967295, false, "", "00", "01", "-1", "+1", "1.0", "1e2", " 1",
    "4294967296", "9007199254740993", "18446744073709551615"].map(effective_revision => ({ effective_revision }))
];

test("missing, unsupported or malformed historical fields never acquire reassuring defaults", async () => {
  for (const patch of malformedEvidence) {
    const h = await harness(c => c.path.startsWith("/operations/history") ? singlePage(record(20, patch)) :
      c.path.startsWith("/operations?id=") ? retained(1, patch) : undefined);
    assert.match(h.text(), /Invalid owner operation record/);
    assert.equal(h.all().find(n => n.tag === "tbody").children.length, 0);
    assert.equal(h.button("Prepare recent JSON").disabled, true);
    assert.equal(h.button("Prepare recent CSV").disabled, true);
    await h.lookup("1");
    assert.match(h.text(), /Invalid or mismatched retained-operation evidence/);
    assert.equal(h.lookupResult().children.length, 0);
    assert.doesNotMatch(h.text(), /None recorded|Electrical evidence only|Hydraulic isolation evidence|Mechanical isolation evidence/);
  }
});

test("CSV and JSON preserve identical classifications, exact revision strings and distinct unknown volumes", async () => {
  for (let rejection = 0; rejection <= 12; ++rejection) {
    const entry = record("18446744073709551615", { rejection, isolation_quality: rejection % 4,
      effective_revision: rejection % 2 ? "4294967295" : "0", reserved_ul: "18446744073709551615",
      estimated_destination_ul: null, uncertain_ul: "0" });
    const h = await harness(c => c.path.startsWith("/operations/history") ? singlePage(entry) : undefined);
    await h.click("Prepare recent JSON");
    const json = JSON.parse(await h.blobs.get(h.download().href).text());
    assert.equal(json.isolation_scope, "recorded_evidence_not_live_safety_guarantee");
    assert.equal(json.electrical_evidence_scope, "not_hydraulic_isolation_or_mechanical_closure");
    assert.equal(json.entries[0].rejection, entry.rejection);
    assert.equal(json.entries[0].isolation_quality, entry.isolation_quality);
    assert.equal(json.entries[0].effective_revision, entry.effective_revision);
    assert.equal(json.entries[0].requested_ul, "9007199254740995");
    assert.equal(json.entries[0].reserved_ul, "18446744073709551615");
    assert.equal(json.entries[0].common_meter_ul, null);
    assert.equal(json.entries[0].estimated_destination_ul, null);
    assert.equal(json.entries[0].uncertain_ul, "0");
    await h.click("Prepare recent CSV");
    const csv = await h.blobs.get(h.download().href).text();
    const [header, row] = csv.split("\r\n\r\n")[1].trim().split("\r\n");
    const cells = line => line.split(",").map(cell => cell === "" ? null : JSON.parse(cell));
    const keys = cells(header), values = cells(row);
    assert.deepEqual(Object.fromEntries(keys.map((key, i) => [key, values[i]])),
      Object.fromEntries(Object.entries(json.entries[0]).map(([key, value]) => [key, value === null ? null : String(value)])));
    for (const [key, value] of Object.entries(json).filter(([key]) => key !== "entries"))
      assert.ok(csv.includes('"# ' + key + '","' + value + '"'), key);
  }
});

test("export revalidates the new historical fields instead of reusing trusted displayed rows", async () => {
  for (const patch of malformedEvidence) {
    for (const format of ["CSV", "JSON"]) {
      const h = await harness(c => c.path.startsWith("/operations/history") ?
        singlePage(record(20, c.path.includes("generation=") ? patch : {})) : undefined);
      await h.click("Prepare recent " + format);
      assert.equal(h.blobs.size, 0); assert.equal(h.download(), undefined);
      assert.match(h.text(), /Invalid owner operation record/);
      assert.equal(h.all().find(n => n.tag === "tbody").children.length, 0);
    }
  }
});

test("shared retained evidence helpers preserve History's strict contract and exact renderer", async () => {
  const data = retained("18446744073709551615", { rejection: 12, effective_revision: "4294967295", isolation_quality: 1 });
  const h = await harness(c => c.path.startsWith("/operations?id=") ? data : undefined);
  await h.lookup(data.id);
  h.context.evidence = data;
  const run = script => vm.runInContext(script, h.context);
  assert.equal(run("historyAuthorityValid({ identity: evidence.authority, retained_lookup: true })"), true);
  assert.equal(run("historyAuthorityValid({ identity: evidence.authority })"), false);
  assert.equal(run("historyRetainedValid(evidence, evidence.id, evidence.authority)"), true);
  for (const patch of [{ permission: true }, { rejection: undefined }, { effective_revision: "4294967296" },
    { isolation_quality: 4 }, { id: 18446744073709551615 }, { time_basis: "utc" }]) {
    h.context.badEvidence = { ...data, ...patch };
    assert.equal(run("historyRetainedValid(badEvidence, evidence.id, evidence.authority)"), false);
  }
  const rendered = run("renderHistoryRetained(evidence)");
  assert.deepEqual(rendered.children.map(n => n.textContent), h.lookupResult().children[0].children.map(n => n.textContent));
  assert.ok(rendered.children.some(n => n.textContent === "Electrical evidence only (not hydraulic isolation or mechanical closure)"));
  assert.equal(run('historyRetainedMissing({ status: 404, body: { error: "not_retained", ready: false, durable: true } })'), true);
  assert.equal(run('historyRetainedMissing({ status: 503, body: { error: "not_retained", ready: false, durable: true } })'), false);
});
