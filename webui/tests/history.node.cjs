const { test } = require("node:test");
const assert = require("node:assert/strict");
const vm = require("node:vm");
const fs = require("node:fs");
const path = require("node:path");
class Element {
  constructor(tag) { this.tag = tag; this.children = []; this.listeners = {}; this.textContent = ""; this.value = ""; }
  appendChild(child) { this.children.push(child); return child; }
  setAttribute(key, value) { this[key] = value; }
  addEventListener(name, fn) { this.listeners[name] = fn; }
  set innerHTML(value) { this.children = []; }
  get innerHTML() { return ""; }
}
const authority = "a".repeat(32), generation = "1".repeat(64);
function record(id, patch = {}) {
  return { id: String(id), zone_id: "9007199254740993", phase: 10, outcome: 4, trigger: 2,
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
const flush = async () => { for (let i = 0; i < 30; ++i) await Promise.resolve(); };
async function harness(handler) {
  const root = new Element("div"), calls = [];
  const context = vm.createContext({ console, AbortController, setTimeout, clearTimeout,
    document: { createElement: tag => new Element(tag), getElementById: () => root },
    renderChart: () => {}, formatTs: () => { throw new Error("Owner monotonic timestamps must not be calendar dates"); },
    renderLogList: () => {},
    fetch: async (url, options = {}) => {
      const call = { path: url.replace("/api/v1", ""), options }; calls.push(call);
      let data = handler && await handler(call);
      if (data === undefined) data = call.path === "/config/owner" ? { available: true } :
        call.path === "/budget" ? budget() : call.path.startsWith("/operations/history") ? page(0) :
          { buckets: [], entries: [], zones: [] };
      return { ok: !data.httpStatus, status: data.httpStatus || 200, json: async () => data };
    },
  });
  for (const file of ["i18n.js", "api.js", "sections/history.js"])
    vm.runInContext(fs.readFileSync(path.join(__dirname, "..", "js", file), "utf8"), context, { filename: file });
  await vm.runInContext("loadHistory()", context); await flush();
  const all = () => { const nodes = []; const visit = n => { nodes.push(n); n.children.forEach(visit); }; visit(root); return nodes; };
  const button = label => all().find(n => n.tag === "button" && n.textContent === label);
  return { calls, context, all, button, text: () => all().map(n => n.textContent).join("\n"),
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
