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
function filterArgs(overrides = {}) {
  return { "owner-history-filter-zone": "", "owner-history-filter-trigger": "",
    "owner-history-filter-outcome": "", "owner-history-filter-start": "",
    "owner-history-filter-end": "", ...overrides };
}
function operationQuery(path) { return new URL(path, "http://example.test").searchParams; }
function filteredData(query, offset = 0, patch = {}) {
  const zone = query.get("zone_id"), trigger = query.get("trigger"), outcome = query.get("outcome");
  const start = query.get("start"), end = query.get("end");
  const accepted = start !== null ? start : "0";
  const values = { zone_id: zone === null ? "9007199254740993" : zone,
    trigger: trigger === null ? 2 : Number(trigger), outcome: outcome === null ? 4 : Number(outcome),
    accepted_us: accepted };
  const ids = [20, 19, 18, 17, 16, 15];
  const entries = ids.slice(offset, offset + 4).map(id => record(id, values));
  return { source: "owner", read_only: true, complete_history: false, coverage: "recent_owner_projection",
    authority, generation, total_projected: ids.length, offset, retained_highwater_id: "20", entries,
    next_offset: offset + entries.length < ids.length ? offset + entries.length : null,
    filtered: true,
    filters: { zone_id: zone, trigger: trigger === null ? null : Number(trigger),
      outcome: outcome === null ? null : Number(outcome), applied: true },
    range: { applied: start !== null || end !== null, field: "accepted_us", start, end,
      semantics: "[start,end)", time_basis: "per_operation_monotonic_us_not_utc", utc: false },
    scan: { scope: "bounded_recent_projection", limit: 8, scanned: ids.length, matched: ids.length,
      truncated: false, retained_gap: true, complete: false }, ...patch };
}
function filteredHistory(handler) {
  return c => {
    if (!c.path.startsWith("/operations/history")) return undefined;
    const query = operationQuery(c.path);
    if (!["zone_id", "trigger", "outcome", "start", "end"].some(key => query.has(key))) return undefined;
    if (handler) { const handled = handler(c, query); if (handled !== undefined) return handled; }
    return filteredData(query, Number(query.get("offset") || 0));
  };
}
function olderFiltered(query, offset = 0) {
  const result = filteredData(query, offset);
  result.entries = result.entries.map((entry, index) => ({ ...entry, id: String(19 - offset - index) }));
  result.scan.scanned = 7;
  return result;
}
const flush = async () => { for (let i = 0; i < 30; ++i) await Promise.resolve(); };
async function harness(handler, { awaitLoad = true, href = null } = {}) {
  const root = new Element("div"), calls = [], blobs = new Map(), revoked = [];
  const visibilityListeners = new Set();
  let urlId = 0;
  const context = vm.createContext({ console, AbortController, setTimeout, clearTimeout, Blob,
    URL: { createObjectURL: blob => { const url = "blob:test/" + ++urlId; blobs.set(url, blob); return url; },
      revokeObjectURL: url => { revoked.push(url); blobs.delete(url); } },
    document: { hidden: false, createElement: tag => new Element(tag), getElementById: () => root,
      addEventListener: (name, fn) => { assert.equal(name, "visibilitychange"); visibilityListeners.add(fn); },
      removeEventListener: (name, fn) => { assert.equal(name, "visibilitychange"); visibilityListeners.delete(fn); } },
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
  if (href !== null) {
    const listeners = new Set();
    const location = new URL(href);
    context.URL = Object.assign(URL, context.URL);
    context.URLSearchParams = URLSearchParams;
    context.window = { location, history: { pushState: (_state, _title, url) => { location.href = url; } },
      addEventListener: (name, fn) => { if (name === "popstate") listeners.add(fn); },
      removeEventListener: (name, fn) => { if (name === "popstate") listeners.delete(fn); } };
    context.navigateHistory = async url => { location.href = url; await Promise.all([...listeners].map(fn => fn({}))); };
  }
  for (const file of ["i18n.js", "api.js", "sections/history.js"])
    vm.runInContext(fs.readFileSync(path.join(__dirname, "..", "js", file), "utf8"), context, { filename: file });
  const loading = vm.runInContext("loadHistory()", context);
  if (awaitLoad) await loading;
  await flush();
  const all = () => { const nodes = []; const visit = n => { nodes.push(n); n.children.forEach(visit); }; visit(root); return nodes; };
  const button = label => all().find(n => n.tag === "button" && n.textContent === label);
  return { calls, context, all, button, blobs, revoked, loading, text: () => all().map(n => n.textContent).join("\n"),
    visibilityListeners,
    setHidden: hidden => {
      context.document.hidden = hidden;
      for (const listener of visibilityListeners) listener();
    },
    download: () => all().find(n => n.tag === "a" && n.hidden === false),
    lookupResult: () => all().find(n => n.id === "owner-history-lookup-result"),
    lookup: async id => {
      const input = all().find(n => n.id === "owner-history-lookup-id"); input.value = id; input.listeners.input();
      const b = button("Read retained operation"), form = all().find(n => n.tag === "form" && n.children.includes(b));
      await form.listeners.submit({ preventDefault() {} }); await flush();
    },
    click: async label => {
      const b = button(label); assert.ok(b && !b.disabled, label);
      if (b === button("Prepare recent JSON") || b === button("Prepare recent CSV") ||
          b === button(vm.runInContext('t("history_owner_prepare_json")', context)) ||
          b === button(vm.runInContext('t("history_owner_prepare_csv")', context)))
        button(vm.runInContext('t("history_export_review")', context)).listeners.click();
      await b.listeners.click(); await flush();
    },
    applyFilters: async values => {
      for (const id of ["owner-history-filter-zone", "owner-history-filter-trigger", "owner-history-filter-outcome",
        "owner-history-filter-start", "owner-history-filter-end"])
        all().find(n => n.id === id).value = values[id] ?? "";
      const b = button("Apply operation filters");
      const form = all().find(n => n.tag === "form" && n.children.includes(b));
      await form.listeners.submit({ preventDefault() {} }); await flush();
    } };
}

test("export scope and validated progress remain separate from list status", async () => {
  let release;
  const h = await harness(filteredHistory((c, q) => {
    if (q.has("generation") && q.get("offset") === "4")
      return new Promise(resolve => { release = () => resolve(olderFiltered(q, 4)); });
    return olderFiltered(q, Number(q.get("offset")));
  }), { href: "http://example.test/?history_op_zone_id=2#history" });
  const pending = h.click("Prepare recent JSON"); await flush();
  const scope = h.all().find(n => n.id === "owner-history-export-scope");
  const status = h.all().find(n => n.id === "owner-history-export-status");
  assert.match(scope.textContent, /Frozen applied filters.*=2/);
  for (const value of [authority, generation, "20", "Matching count: 6", "not UTC", "not complete history"]) assert.ok(scope.textContent.includes(value));
  assert.match(status.textContent, /4 \/ 6 records validated/);
  assert.match(h.text(), /4 \/ 6 matching operations in the bounded projection displayed/);
  assert.equal(h.download(), undefined); assert.equal(h.blobs.size, 0);
  release(); await pending;
  assert.ok(h.download()); assert.match(status.textContent, /6/);
});

test("export rejects late malformed and conflicting pages and cancels without stale progress", async () => {
  for (const defect of ["malformed", "pin", "conflict", "cancel"]) {
    let release;
    const h = await harness(c => {
      if (!c.path.startsWith("/operations/history")) return undefined;
      const q = operationQuery(c.path), offset = Number(q.get("offset"));
      if (q.has("generation") && offset === 4) return new Promise(resolve => { release = () => resolve(
        defect === "conflict" ? { httpStatus: 409, error: "conflict" } :
          page(4, defect === "pin" ? { authority: "b".repeat(32) } : defect === "malformed" ? { entries: [] } : {})); });
      return page(offset);
    });
    const pending = h.click("Prepare recent JSON"); await flush();
    const status = h.all().find(n => n.id === "owner-history-export-status");
    assert.match(status.textContent, /4 \/ 6/);
    if (defect === "cancel") h.setHidden(true);
    release(); await pending;
    assert.equal(h.download(), undefined); assert.equal(h.blobs.size, 0);
    assert.doesNotMatch(status.textContent, /4 \/ 6/);
    assert.match(status.textContent, defect === "cancel" ? /cancelled/i : defect === "conflict" ? /conflict/i : /failed/i);
    const input = h.all().find(n => n.id === "owner-history-filter-zone");
    input.value = "2"; input.listeners.input();
    assert.equal(status.textContent, defect === "cancel" ? "Export cancelled; no file offered." : "");
  }
});

test("filter edits, refresh and URL traversal clear prepared export state", async () => {
  for (const action of ["filter", "refresh", "url"]) {
    const h = await harness(c => c.path.includes("offset=4") ? page(4) : undefined,
      { href: "http://example.test/#history" });
    await h.click("Prepare recent JSON");
    const link = h.download(), url = link.href;
    const scope = h.all().find(n => n.id === "owner-history-export-scope");
    const status = h.all().find(n => n.id === "owner-history-export-status");
    if (action === "filter") {
      const input = h.all().find(n => n.id === "owner-history-filter-zone");
      input.value = "2"; input.listeners.input(); input.listeners.change();
      assert.match(status.textContent, /cancelled/i);
    } else if (action === "refresh") await h.click("Refresh retained history");
    else await h.context.navigateHistory("http://example.test/?history_op_bad=1#history");
    assert.equal(link.hidden, true); assert.equal(link.href, undefined);
    assert.ok(h.revoked.includes(url)); assert.equal(scope.textContent, "");
    assert.doesNotMatch(status.textContent, /validated|assembled/i);
  }
});

test("export scope and status use Russian translations", async () => {
  const h = await harness(c => c.path.includes("offset=4") ? page(4) : undefined);
  vm.runInContext('setLocale("ru")', h.context);
  await vm.runInContext("loadHistory()", h.context);
  await h.click(vm.runInContext('t("history_owner_prepare_json")', h.context));
  assert.match(h.all().find(n => n.id === "owner-history-export-scope").textContent, /Зафиксированные применённые фильтры/);
  assert.match(h.all().find(n => n.id === "owner-history-export-scope").textContent, /не полная история/);
  assert.ok(h.download());
});

test("review freezes scope without acquiring pages and invalidates before format selection", async () => {
  for (const action of ["filter", "refresh", "url", "hide", "navigation"]) {
    const h = await harness(c => c.path.includes("offset=4") ? page(4) : undefined,
      { href: "http://example.test/#history" });
    const before = h.calls.length;
    await h.click("Review operations export scope");
    const scope = h.all().find(n => n.id === "owner-history-export-scope");
    assert.equal(h.calls.length, before);
    for (const text of [authority, generation, "20", "Matching count: 6", "No accepted-time range"]) assert.ok(scope.textContent.includes(text));
    if (action === "filter") {
      const input = h.all().find(n => n.id === "owner-history-filter-zone");
      input.value = "2"; input.listeners.input(); input.listeners.change();
      assert.match(h.all().find(n => n.id === "owner-history-export-status").textContent, /cancelled/i);
    } else if (action === "refresh") await h.click("Refresh retained history");
    else if (action === "url") await h.context.navigateHistory("http://example.test/?history_op_bad=1#history");
    else if (action === "hide") h.setHidden(true);
    else h.context.leaveHistory();
    const after = h.calls.length;
    await h.button("Prepare recent JSON").listeners.click(); await flush();
    assert.equal(h.calls.length, after); assert.equal(h.download(), undefined); assert.equal(scope.textContent, "");
  }
});

test("pending Apply stays fenced across edits and overlapping late responses", async () => {
  for (const oldFirst of [true, false]) {
    const releases = {};
    const h = await harness(filteredHistory((c, q) => {
      const zone = q.get("zone_id"), result = filteredData(q, Number(q.get("offset")),
        { generation: zone === "3" ? "2".repeat(64) : generation });
      if (!q.has("generation") && (zone === "2" || zone === "3"))
        return new Promise(resolve => { releases[zone] = () => resolve(result); });
      return result;
    }), { href: "http://example.test/#history" });
    await h.click("Review operations export scope");
    const first = h.applyFilters(filterArgs({ "owner-history-filter-zone": "2" })); await flush();
    const firstSignal = h.calls.findLast(c => c.path.includes("zone_id=2")).options.signal;
    const select = h.all().find(n => n.id === "owner-history-filter-trigger");
    select.value = "2"; select.listeners.input(); select.listeners.change();
    const review = h.button("Review operations export scope"), format = h.button("Prepare recent JSON");
    assert.equal(review.disabled, true); assert.equal(format.disabled, true);
    const second = h.applyFilters(filterArgs({ "owner-history-filter-zone": "3" })); await flush();
    assert.equal(firstSignal.aborted, true);
    if (oldFirst) {
      releases["2"](); await first;
      assert.equal(review.disabled, true); assert.equal(format.disabled, true);
      select.listeners.input(); select.listeners.change();
      assert.equal(review.disabled, true);
      releases["3"](); await second;
    } else {
      releases["3"](); await second;
      releases["2"](); await first;
    }
    assert.equal(review.disabled, false);
    const before = h.calls.length;
    await format.listeners.click(); assert.equal(h.calls.length, before);
    await h.click("Review operations export scope");
    const scope = h.all().find(n => n.id === "owner-history-export-scope").textContent;
    assert.match(scope, /Zone ID \(exact decimal\)=3/); assert.ok(scope.includes("2".repeat(64)));
    await format.listeners.click(); await flush();
    const data = JSON.parse(await h.blobs.get(h.download().href).text());
    assert.equal(JSON.parse(data.filters).zone_id, "3"); assert.equal(data.generation, "2".repeat(64));
  }
});

test("export discloses unknown accepted time policy for ranged and non-time filters", async () => {
  for (const ranged of [false, true]) {
    const search = ranged ? "history_op_zone_id=2&history_op_start=10" : "history_op_zone_id=2";
    const h = await harness(filteredHistory(), { href: "http://example.test/?" + search + "#history" });
    for (const format of ["JSON", "CSV"]) {
      await h.click("Review operations export scope");
      const scope = h.all().find(n => n.id === "owner-history-export-scope").textContent;
      assert.match(scope, ranged ? /unknown accepted_us are excluded/ : /No accepted-time range is applied/);
      await h.button("Prepare recent " + format).listeners.click(); await flush();
      const body = await h.blobs.get(h.download().href).text();
      const basis = ranged ? "per_operation_monotonic_us_not_utc" : "not_applied";
      const policy = ranged ? "excluded_when_range_applied" : "not_filtered_by_accepted_time";
      if (format === "JSON") {
        const data = JSON.parse(body); assert.equal(data.filter_time_basis, basis); assert.equal(data.accepted_us_unknown_policy, policy);
      } else {
        assert.ok(body.includes('"# filter_time_basis","' + basis + '"'));
        assert.ok(body.includes('"# accepted_us_unknown_policy","' + policy + '"'));
      }
    }
  }
});

test("URL filters restore exact decimals and Apply commits only validated scope", async () => {
  const h = await harness(filteredHistory(), { href: "http://example.test/?other=keep&history_op_zone_id=9007199254740993#history" });
  assert.ok(h.calls.some(c => c.path.includes("zone_id=9007199254740993")));
  await h.applyFilters(filterArgs({ "owner-history-filter-start": "10", "owner-history-filter-end": "20" }));
  assert.equal(h.context.window.location.search, "?other=keep&history_op_start=10&history_op_end=20");
  assert.equal(h.context.window.location.hash, "#history");
  const before = h.context.window.location.href;
  await h.applyFilters(filterArgs({ "owner-history-filter-zone": "01" }));
  assert.equal(h.context.window.location.href, before);
});

test("invalid URL filters never issue an unfiltered operation query", async () => {
  for (const search of ["history_op_zone_id=", "history_op_zone_id=1&history_op_zone_id=2",
    "history_op_unknown=1", "history_op_start=20&history_op_end=10", "history_op_trigger=1e0"]) {
    const h = await harness(filteredHistory(), { href: "http://example.test/?" + search + "#history" });
    assert.equal(h.calls.some(c => c.path.startsWith("/operations/history")), false);
    assert.match(h.text(), /Invalid operation filters in URL/);
    assert.equal(h.button("Refresh retained history").disabled, true);
  }
});

test("history traversal restores scopes and failed restores preserve prior evidence and visited URL", async () => {
  const h = await harness(filteredHistory((c, q) => q.get("zone_id") === "2" ? { httpStatus: 503, error: "offline" } : undefined),
    { href: "http://example.test/?x=1&history_op_zone_id=1#history" });
  const url = "http://example.test/?x=1&history_op_zone_id=2#history";
  await h.context.navigateHistory(url);
  assert.equal(h.context.window.location.href, url);
  assert.match(h.text(), /scope.*retained|previous/i);
  assert.match(h.text(), /9007199254740995 uL/);
  const before = h.calls.length;
  await h.context.navigateHistory("http://example.test/?x=1&history_op_bad=1#history");
  assert.equal(h.calls.length, before);
  assert.match(h.text(), /Invalid operation filters in URL/);
  await h.context.navigateHistory("http://example.test/?x=1&history_op_zone_id=3#history");
  assert.ok(h.calls.some(c => c.path.includes("zone_id=3")));
});

test("failed restores retry the visited scope; invalid restores remain fail-closed", async () => {
  for (const target of ["history_op_zone_id=2", "history_op_bad=1"]) {
    const h = await harness(filteredHistory((c, q) => q.get("zone_id") === "2" ? { httpStatus: 503, error: "offline" } : undefined),
      { href: "http://example.test/?history_op_zone_id=1#history" });
    await h.context.navigateHistory("http://example.test/?" + target + "#history");
    assert.match(h.text(), /9007199254740995 uL/);
    const before = h.calls.length;
    for (const label of ["Load more retained operations", "Prepare recent CSV", "Prepare recent JSON"]) {
      const button = h.button(label);
      assert.equal(button.disabled, true, label);
      await button.listeners.click();
    }
    h.setHidden(true); h.setHidden(false);
    assert.equal(h.calls.length, before);
    assert.equal(h.button("Refresh retained history").disabled, target === "history_op_bad=1");
    if (target === "history_op_zone_id=2") {
      await h.click("Refresh retained history");
      assert.ok(h.calls.at(-1).path.includes("zone_id=2"));
      assert.equal(h.context.window.location.search, "?history_op_zone_id=2");
    } else {
      await h.button("Refresh retained history").listeners.click();
      assert.equal(h.calls.length, before);
    }
    await h.applyFilters(filterArgs({ "owner-history-filter-zone": "3" }));
    assert.match(h.context.window.location.search, /history_op_zone_id=3/);
    assert.equal(h.button("Refresh retained history").disabled, false);
    assert.equal(h.button("Load more retained operations").disabled, false);
    assert.equal(h.button("Prepare recent JSON").disabled, false);
  }
});

test("successful retry restores visited scope and late retry cannot cross navigation", async () => {
  let failures = 1, release;
  const h = await harness(filteredHistory((c, q) => {
    if (q.get("zone_id") !== "2") return undefined;
    if (failures-- > 0) return { httpStatus: 503, error: "offline" };
    if (failures < -1) return new Promise(resolve => { release = () => resolve(filteredData(q)); });
    return filteredData(q);
  }), { href: "http://example.test/?history_op_zone_id=1#history" });
  await h.context.navigateHistory("http://example.test/?history_op_zone_id=2#history");
  await h.click("Refresh retained history");
  assert.match(h.text(), /Zone ID \(exact decimal\)=2/);
  assert.equal(h.button("Prepare recent JSON").disabled, false);
  const pending = h.click("Refresh retained history");
  await flush();
  await h.context.navigateHistory("http://example.test/?history_op_bad=1#history");
  release(); await pending;
  assert.match(h.text(), /Invalid operation filters in URL/);
  assert.equal(h.button("Prepare recent JSON").disabled, true);
});

test("filtered older and empty matches retain the unfiltered high-water mark", async () => {
  for (const ids of [[19, 18], []]) {
    const h = await harness(filteredHistory((c, q) => filteredData(q, 0, {
      total_projected: ids.length, entries: ids.map(id => record(id, { zone_id: "2" })), next_offset: null,
      scan: { scope: "bounded_recent_projection", limit: 8, scanned: 6, matched: ids.length,
        truncated: false, retained_gap: true, complete: false },
    })), { href: "http://example.test/?history_op_zone_id=2#history" });
    assert.doesNotMatch(h.text(), /Owner evidence unavailable|Invalid filtered/);
    assert.equal(h.button("Prepare recent JSON").disabled, false);
    await h.click("Prepare recent JSON");
    const data = JSON.parse(await h.blobs.get(h.download().href).text());
    assert.equal(data.retained_highwater_id, "20");
    assert.deepEqual(data.entries.map(row => row.id), ids.map(String));
  }
});

test("filtered results still reject IDs above high-water and non-descending order", async () => {
  for (const ids of [[21], [19, 20]]) {
    const h = await harness(filteredHistory((c, q) => filteredData(q, 0, {
      total_projected: ids.length, entries: ids.map(id => record(id, { zone_id: "2" })), next_offset: null,
      scan: { scope: "bounded_recent_projection", limit: 8, scanned: 6, matched: ids.length,
        truncated: false, retained_gap: true, complete: false },
    })), { href: "http://example.test/?history_op_zone_id=2#history" });
    assert.match(h.text(), /Owner evidence unavailable/);
    assert.equal(h.button("Prepare recent JSON").disabled, true);
  }
});

test("filtered multipage older matches continue and export CSV and JSON with the same pin", async () => {
  const h = await harness(filteredHistory((c, q) => olderFiltered(q, Number(q.get("offset")))),
    { href: "http://example.test/?history_op_zone_id=2#history" });
  await h.click("Load more retained operations");
  assert.match(h.text(), /6 \/ 6 matching operations/);
  for (const format of ["JSON", "CSV"]) {
    await h.click("Prepare recent " + format);
    const body = await h.blobs.get(h.download().href).text();
    if (format === "JSON") {
      const data = JSON.parse(body);
      assert.deepEqual(data.entries.map(row => row.id), ["19", "18", "17", "16", "15", "14"]);
      assert.equal(data.retained_highwater_id, "20");
    } else {
      assert.match(body, /"# retained_highwater_id","20"/);
      for (const id of ["19", "18", "17", "16", "15", "14"]) assert.match(body, new RegExp('"' + id + '","2"'));
    }
    const calls = h.calls.filter(c => c.path.startsWith("/operations/history") && c.path.includes("generation="));
    assert.ok(calls.some(c => c.path.includes("offset=0") && c.path.includes("zone_id=2")));
    assert.ok(calls.some(c => c.path.includes("offset=4") && c.path.includes("generation=" + generation)));
  }
});

test("filtered scan contradictions are rejected on first, continuation and export pages", async () => {
  for (const stage of ["first", "continuation", "export-first", "export-continuation"]) {
    for (const defect of ["matched", "zero-scanned", "zero-highwater"]) {
      const h = await harness(filteredHistory((c, q) => {
        const offset = Number(q.get("offset")), pinned = q.has("generation");
        const bad = stage === "first" ? !pinned && offset === 0 :
          stage === "continuation" ? pinned && offset === 4 :
          stage === "export-first" ? pinned && offset === 0 : pinned && offset === 4;
        const result = olderFiltered(q, offset);
        if (bad) {
          if (defect === "matched") result.scan.scanned = 5;
          if (defect === "zero-scanned") result.scan.scanned = 0;
          if (defect === "zero-highwater") result.retained_highwater_id = "0";
        }
        return result;
      }), { href: "http://example.test/?history_op_zone_id=2#history" });
      if (stage === "continuation") await h.click("Load more retained operations");
      if (stage.startsWith("export")) await h.click("Prepare recent JSON");
      assert.match(h.text(), /Owner evidence unavailable|Invalid filtered owner history snapshot|Invalid owner/);
      assert.equal(h.download(), undefined);
      assert.equal(h.blobs.size, 0);
    }
  }
});

test("empty filtered scans and high-water agree in both directions", async () => {
  for (const [scanned, highwater, valid] of [[0, "0", true], [0, "20", false], [1, "0", false], [1, "20", true]]) {
    const h = await harness(filteredHistory((c, q) => filteredData(q, 0, {
      total_projected: 0, retained_highwater_id: highwater, entries: [], next_offset: null,
      scan: { scope: "bounded_recent_projection", limit: 8, scanned, matched: 0,
        truncated: false, retained_gap: true, complete: false },
    })), { href: "http://example.test/?history_op_zone_id=2#history" });
    assert.equal(h.button("Prepare recent JSON").disabled, !valid);
  }
});

test("filtered continuation and exports reject changes to the snapshot pin", async () => {
  for (const stage of ["continuation", "export-first", "export-continuation"]) {
    for (const field of ["authority", "generation", "retained_highwater_id", "total_projected"]) {
      const h = await harness(filteredHistory((c, q) => {
        const offset = Number(q.get("offset")), pinned = q.has("generation");
        const bad = stage === "continuation" ? pinned && offset === 4 :
          stage === "export-first" ? pinned && offset === 0 : pinned && offset === 4;
        const result = olderFiltered(q, offset);
        if (bad) result[field] = field === "authority" ? "b".repeat(32) : field === "generation" ? "2".repeat(64) :
          field === "retained_highwater_id" ? "21" : 7;
        return result;
      }), { href: "http://example.test/?history_op_zone_id=2#history" });
      if (stage === "continuation") await h.click("Load more retained operations");
      else await h.click("Prepare recent CSV");
      assert.equal(h.blobs.size, 0);
      assert.equal(h.download(), undefined);
      assert.match(h.text(), /Owner evidence unavailable|Previous pages were discarded/);
    }
  }
});

test("filtered continuation and both exports reject individually valid changed scan counts", async () => {
  for (const stage of ["continuation", "export-first", "export-continuation"]) {
    for (const format of ["CSV", "JSON"]) {
      for (const scanned of [6, 8]) {
        const h = await harness(filteredHistory((c, q) => {
          const offset = Number(q.get("offset")), pinned = q.has("generation");
          const bad = stage === "continuation" ? pinned && offset === 4 :
            stage === "export-first" ? pinned && offset === 0 : pinned && offset === 4;
          const result = olderFiltered(q, offset);
          if (bad) result.scan.scanned = scanned;
          return result;
        }), { href: "http://example.test/?history_op_zone_id=2#history" });
        if (stage === "continuation") await h.click("Load more retained operations");
        else await h.click("Prepare recent " + format);
        assert.match(h.text(), /Owner evidence unavailable|Previous pages were discarded/);
        assert.equal(h.blobs.size, 0);
        assert.equal(h.download(), undefined);
      }
    }
  }
});

test("invalid submission invalidates an earlier pending Apply without changing URL or evidence", async () => {
  let release;
  const h = await harness(filteredHistory((c, q) => q.get("zone_id") === "2" ?
    new Promise(resolve => { release = () => resolve(filteredData(q)); }) : undefined),
    { href: "http://example.test/?history_op_zone_id=1#history" });
  const pending = h.applyFilters(filterArgs({ "owner-history-filter-zone": "2" }));
  await flush();
  await h.applyFilters(filterArgs({ "owner-history-filter-zone": "01" }));
  release(); await pending;
  assert.equal(h.context.window.location.search, "?history_op_zone_id=1");
  assert.match(h.text(), /exact nonzero decimal zone ID/);
  assert.equal(h.button("Refresh retained history").disabled, false);
});

test("pending Apply cannot commit across route departure or URL change before navigation event", async () => {
  for (const event of [true, false]) {
    let release;
    const h = await harness(filteredHistory((c, q) => q.get("zone_id") === "2" ?
      new Promise(resolve => { release = () => resolve(filteredData(q)); }) : undefined),
      { href: "http://example.test/?history_op_zone_id=1#history" });
    const pending = h.applyFilters(filterArgs({ "owner-history-filter-zone": "2" }));
    await flush();
    const destination = "http://example.test/?history_op_zone_id=3#logs";
    if (event) await h.context.navigateHistory(destination);
    else h.context.window.location.href = destination;
    release(); await pending;
    assert.equal(h.context.window.location.href, destination);
    assert.doesNotMatch(h.text(), /Zone ID=2/);
  }
});

test("late restoration cannot replace a newer invalid navigation", async () => {
  let release;
  const h = await harness(filteredHistory((c, q) => q.get("zone_id") === "2" ?
    new Promise(resolve => { release = () => resolve(filteredData(q)); }) : undefined),
    { href: "http://example.test/?history_op_zone_id=1#history" });
  const pending = h.context.navigateHistory("http://example.test/?history_op_zone_id=2#history");
  await flush();
  await h.context.navigateHistory("http://example.test/?history_op_bad=1#history");
  release(); await pending;
  assert.match(h.text(), /Invalid operation filters in URL/);
  assert.equal(h.button("Refresh retained history").disabled, true);
  assert.equal(h.button("Prepare recent JSON").disabled, true);
});
test("owner history preserves exact quantities, explicit unknowns and incomplete coverage", async () => {
  const h = await harness();
  assert.match(h.text(), /9007199254740995 uL/);
  assert.match(h.text(), /18446744073709551615 uL/);
  assert.match(h.text(), /Unknown/); assert.match(h.text(), /0 uL/);
  assert.match(h.text(), /not complete lifetime history/);
  assert.match(h.text(), /not per-plant delivery receipts/);
  assert.match(h.text(), /not measured lifetime consumption/);
  assert.match(h.text(), /Terminal \/ Uncertain/);
  assert.equal(h.calls.some(c => c.path.startsWith("/history/") &&
    !c.path.startsWith("/history/usage/canonical")), false);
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
  h.button("Review operations export scope").listeners.click();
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
  other.button("Review operations export scope").listeners.click();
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

test("hiding the tab revokes prepared exports without recreating them on return", async () => {
  for (const format of ["CSV", "JSON"]) {
    const h = await harness(c => c.path.includes("offset=4") ? page(4) : undefined);
    await h.click("Prepare recent " + format);
    const link = h.download(), url = link.href, before = h.calls.length;
    h.setHidden(true);
    assert.deepEqual(h.revoked, [url]); assert.equal(h.blobs.size, 0);
    assert.equal(link.hidden, true); assert.equal(link.href, undefined);
    assert.doesNotMatch(h.text(), /operations assembled/);
    h.setHidden(false);
    assert.equal(h.download(), undefined); assert.equal(h.calls.length, before);
    await h.click("Prepare recent " + format);
    assert.ok(h.download()); assert.notEqual(h.download().href, url);
  }
});

test("hidden tabs refuse export acquisition before making a request", async () => {
  const h = await harness(), before = h.calls.length;
  h.setHidden(true);
  await h.click("Prepare recent CSV"); await h.click("Prepare recent JSON");
  assert.equal(h.calls.length, before); assert.equal(h.blobs.size, 0);
  assert.equal(h.download(), undefined);
});

test("hidden exports are aborted and delayed pages cannot publish after returning", async () => {
  for (const offset of [0, 4]) {
    for (const failed of [false, true]) {
      let release;
      const h = await harness(c => c.path.includes("generation=") && c.path.includes("offset=" + offset) ?
        new Promise(resolve => { release = resolve; }) : c.path.includes("offset=4") ? page(4) : undefined);
      h.button("Review operations export scope").listeners.click();
      const pending = h.button("Prepare recent JSON").listeners.click(); await flush();
      const signal = h.calls.at(-1).options.signal, before = h.calls.length;
      h.setHidden(true); assert.equal(signal.aborted, true);
      assert.equal(h.button("Prepare recent JSON").disabled, false);
      h.setHidden(false);
      release(failed ? { httpStatus: 503, error: "delayed_export_failure" } : page(offset)); await pending;
      assert.equal(h.calls.length, before); assert.equal(h.blobs.size, 0);
      assert.equal(h.download(), undefined);
      assert.equal(h.all().find(n => n.tag === "tbody").children.length, 4);
      assert.doesNotMatch(h.text(), /delayed_export_failure/);
    }
  }
});

test("export response visibility guards work even before visibilitychange is dispatched", async () => {
  let release;
  const h = await harness(c => c.path.includes("offset=4") ? new Promise(resolve => { release = resolve; }) : undefined);
  h.button("Review operations export scope").listeners.click();
  const pending = h.button("Prepare recent JSON").listeners.click(); await flush();
  h.context.document.hidden = true;
  release(page(4)); await pending;
  assert.equal(h.blobs.size, 0); assert.equal(h.download(), undefined);
});

test("history reload and repeated disposal remove visibility listeners without accumulation", async () => {
  const h = await harness(c => c.path.includes("offset=4") ? page(4) : undefined);
  assert.equal(h.visibilityListeners.size, 1);
  const oldListener = [...h.visibilityListeners][0];
  await vm.runInContext("loadHistory()", h.context);
  assert.equal(h.visibilityListeners.size, 1); assert.equal(h.visibilityListeners.has(oldListener), false);
  await h.click("Prepare recent JSON"); const url = h.download().href;
  h.context.leaveHistory(); h.context.leaveHistory();
  assert.equal(h.visibilityListeners.size, 0); assert.deepEqual(h.revoked, [url]);
  h.setHidden(true); h.setHidden(false);
  assert.deepEqual(h.revoked, [url]); assert.equal(h.download(), undefined);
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

test("cancelled export does not strand a pending initial budget read", async () => {
  for (const cancellation of ["filter", "hidden"]) {
    let releaseBudget, releasePage;
    const h = await harness(c => {
      if (c.path === "/budget") return new Promise(resolve => { releaseBudget = resolve; });
      if (c.path.startsWith("/operations/history") && c.path.includes("generation="))
        return new Promise(resolve => { releasePage = resolve; });
    }, { awaitLoad: false });
    const pending = h.click("Prepare recent JSON"); await flush();
    if (cancellation === "filter") {
      const input = h.all().find(n => n.id === "owner-history-filter-zone");
      input.value = "2"; input.listeners.input(); input.listeners.change();
    } else h.setHidden(true);
    releaseBudget(budget({ inventory_ul: "777" })); await h.loading; await flush();
    assert.match(h.text(), /777 uL/);
    releasePage(page(0)); await pending;
    assert.equal(h.download(), undefined); assert.match(h.text(), /777 uL/);
  }
});

test("invalid Apply during initial page load clears loading and ignores its late result", async () => {
  let release;
  const h = await harness(c => c.path.startsWith("/operations/history") ?
    new Promise(resolve => { release = resolve; }) : undefined, { awaitLoad: false });
  const signal = h.calls.find(c => c.path.startsWith("/operations/history")).options.signal;
  await h.applyFilters(filterArgs({ "owner-history-filter-zone": "01" }));
  assert.equal(signal.aborted, true);
  assert.match(h.text(), /Owner evidence unavailable/);
  assert.match(h.text(), /exact nonzero decimal zone ID/);
  assert.doesNotMatch(h.text(), /Reading owner evidence/);
  release(page(0)); await h.loading; await flush();
  assert.match(h.text(), /Owner evidence unavailable/);
  assert.equal(h.button("Review operations export scope").disabled, true);
});

test("new owner snapshot aborts and fences an older authority budget", async () => {
  let release, reads = 0, pages = 0;
  const replacement = "b".repeat(32);
  const h = await harness(c => {
    if (c.path.startsWith("/operations/history")) return page(0, { authority: ++pages === 1 ? authority : replacement });
    if (c.path === "/budget") return ++reads === 1 ? new Promise(resolve => { release = resolve; }) :
      budget({ authority: replacement, inventory_ul: "999" });
  }, { awaitLoad: false });
  const signal = h.calls.find(c => c.path === "/budget").options.signal;
  await h.click("Refresh retained history");
  assert.equal(signal.aborted, true); assert.match(h.text(), /999 uL/);
  release(budget({ inventory_ul: "888" })); await h.loading; await flush();
  assert.match(h.text(), /999 uL/); assert.doesNotMatch(h.text(), /888 uL/);
});

test("continuation preserves pending budget only while the pinned snapshot remains valid", async () => {
  for (const outcome of ["success-budget-first", "success-page-first", "failure"]) {
    let releaseBudget, releasePage;
    const h = await harness(c => {
      if (c.path === "/budget") return new Promise(resolve => { releaseBudget = resolve; });
      if (c.path.includes("offset=4")) return new Promise(resolve => { releasePage = resolve; });
    }, { awaitLoad: false });
    const signal = h.calls.find(c => c.path === "/budget").options.signal;
    const pending = h.click("Load more retained operations"); await flush();
    assert.equal(signal.aborted, false);
    if (outcome === "success-budget-first") {
      releaseBudget(budget({ inventory_ul: "777" })); await h.loading; await flush();
      assert.match(h.text(), /777 uL/);
    }
    releasePage(outcome === "failure" ? { httpStatus: 409, error: "changed" } : page(4));
    await pending;
    if (outcome !== "success-budget-first") {
      assert.equal(signal.aborted, outcome === "failure");
      releaseBudget(budget({ inventory_ul: "777" })); await h.loading; await flush();
    }
    if (outcome === "failure") {
      assert.doesNotMatch(h.text(), /777 uL/);
      assert.match(h.text(), /Owner evidence unavailable/);
    } else {
      assert.match(h.text(), /777 uL/); assert.match(h.text(), /6 \/ 6/);
    }
    assert.equal(h.calls.filter(c => c.path === "/budget").length, 1);
  }
});

test("refresh superseding continuation aborts and fences its pending budget and page", async () => {
  let releaseBudget, releasePage, budgets = 0, pages = 0;
  const replacement = "b".repeat(32);
  const h = await harness(c => {
    if (c.path === "/budget") return ++budgets === 1 ? new Promise(resolve => { releaseBudget = resolve; }) :
      budget({ authority: replacement, inventory_ul: "999" });
    if (c.path.includes("offset=4")) return new Promise(resolve => { releasePage = resolve; });
    if (c.path.startsWith("/operations/history")) return page(0, { authority: ++pages === 1 ? authority : replacement });
  }, { awaitLoad: false });
  const budgetSignal = h.calls.find(c => c.path === "/budget").options.signal;
  const pending = h.click("Load more retained operations"); await flush();
  const pageSignal = h.calls.find(c => c.path.includes("offset=4")).options.signal;
  await h.button("Refresh retained history").listeners.click(); await flush();
  assert.equal(pageSignal.aborted, true); assert.equal(budgetSignal.aborted, true);
  assert.match(h.text(), /999 uL/);
  releasePage(page(4)); releaseBudget(budget({ inventory_ul: "888" })); await pending; await h.loading; await flush();
  assert.match(h.text(), /999 uL/); assert.doesNotMatch(h.text(), /888 uL/);
  assert.doesNotMatch(h.text(), /6 \/ 6/);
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

function canonicalUsage(patch = {}) {
  return { volume_ul: "300", qualified_operations: 3, zero_operations: 1,
    unknown_operations: 2, retained_events: 8, truncated: false, complete: false,
    time_basis: "owner_monotonic_us_not_utc", ...patch };
}

async function canonicalHarness(handler, options) {
  const h = await harness(c => {
    if (c.path === "/config/owner") return { available: false };
    if (c.path.startsWith("/history/usage/canonical")) {
      const result = handler && handler(c);
      if (result !== undefined) return result;
      return canonicalUsage();
    }
    if (c.path.startsWith("/history/usage")) {
      const q = new URL(c.path, "http://example.test").searchParams;
      return usage(q.has("start") ? Number(q.get("start")) : null, q.has("end") ? Number(q.get("end")) : null);
    }
  }, options);
  h.submitCanonical = (start, end) => {
    const form = h.all().find(n => n.tag === "form" &&
      n.children.some(child => child.input && child.input.id === "canonical-usage-start"));
    h.all().find(n => n.id === "canonical-usage-start").value = start;
    h.all().find(n => n.id === "canonical-usage-end").value = end;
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

test("owner history renders canonical usage without scalar fallback", async () => {
  const h = await harness(c => c.path === "/history/usage/canonical" ? canonicalUsage() : undefined);
  assert.match(h.text(), /Canonical retained usage/);
  assert.match(h.text(), /Canonical retained volume \(uL\)\n300 uL/);
  assert.equal(h.calls.some(c => c.path === "/history/usage/canonical"), true);
  assert.equal(h.calls.some(c => c.path === "/history/usage"), false);
  assert.equal(h.calls.some(c => c.options.method), false);
});

test("canonical usage renders deduplicated terminal counts and stays separate from scalar usage", async () => {
  const h = await canonicalHarness(() => canonicalUsage({ truncated: true }));
  assert.match(h.text(), /Canonical retained usage/);
  assert.match(h.text(), /Canonical retained volume \(uL\)\n300 uL/);
  assert.match(h.text(), /Qualified operations \(deduplicated terminal\)\n3/);
  assert.match(h.text(), /Known-zero qualified operations\n1/);
  assert.match(h.text(), /Unknown-volume operations \(excluded from sum\)\n2/);
  assert.match(h.text(), /Retained events \(this owner store\)\n8/);
  assert.match(h.text(), /Retained canonical events: 8; truncated=true; complete=false\./);
  assert.match(h.text(), /owner_monotonic_us_not_utc/);
  assert.match(h.text(), /not total consumption or lifetime usage/i);
  assert.match(h.text(), /Unknown-volume operations are reported separately/);
  assert.match(h.text(), /retained event ring has dropped older events/i);
  assert.match(h.text(), /Total\n300 ml/);
  assert.equal(h.calls.some(c => c.path === "/history/usage/canonical"), true);
  assert.equal(h.calls.some(c => c.path === "/history/usage"), true);
  assert.equal(h.calls.some(c => c.options.method), false);
});

test("canonical usage distinguishes an empty retained set from unavailable and typed errors", async () => {
  const empty = await canonicalHarness(() => canonicalUsage({ volume_ul: "0", qualified_operations: 0,
    zero_operations: 0, unknown_operations: 0, retained_events: 0 }));
  assert.match(empty.text(), /Canonical retained volume \(uL\)\n0 uL/);
  assert.match(empty.text(), /No retained terminal operation events/);
  assert.match(empty.text(), /empty retained set, not unavailable/);
  assert.doesNotMatch(empty.text(), /Canonical retained usage unavailable/);
  for (const [response, pattern] of [
    [{ httpStatus: 503, error: "service_unavailable" }, /Canonical usage unavailable \(503 or no response\)/],
    [{ httpStatus: 400, error: "bad_request" }, /Canonical usage request rejected \(400\)/],
    [canonicalUsage({ complete: true }), /Canonical usage response malformed/]]) {
    const h = await canonicalHarness(() => response);
    assert.match(h.text(), pattern);
    assert.match(h.text(), /Canonical retained usage unavailable; no canonical values are displayed\./);
    assert.doesNotMatch(h.text(), /Canonical retained volume \(uL\)/);
  }
});

test("canonical usage rejects every malformed field instead of rendering zero or success", async () => {
  for (const response of [
    canonicalUsage({ volume_ul: 300 }), canonicalUsage({ volume_ul: "0300" }),
    canonicalUsage({ volume_ul: "-1" }), canonicalUsage({ volume_ul: "" }),
    canonicalUsage({ volume_ul: "18446744073709551616" }),
    canonicalUsage({ qualified_operations: -1 }), canonicalUsage({ qualified_operations: "3" }),
    canonicalUsage({ zero_operations: 1.5 }), canonicalUsage({ unknown_operations: -1 }),
    canonicalUsage({ retained_events: null }), canonicalUsage({ zero_operations: 4 }),
    canonicalUsage({ retained_events: 2 }), canonicalUsage({ truncated: "false" }),
    canonicalUsage({ complete: true }), canonicalUsage({ time_basis: "utc" }),
    { volume_ul: "0" }]) {
    const h = await canonicalHarness(() => response);
    assert.match(h.text(), /Canonical usage response malformed/);
    assert.doesNotMatch(h.text(), /Canonical retained volume \(uL\)/);
  }
});

test("canonical usage validates owner-monotonic bounds locally before any query", async () => {
  const h = await canonicalHarness(), before = h.calls.length;
  for (const [start, end] of [["200", "100"], ["01", "200"], ["-0", ""], ["+1", ""],
    [" 1", ""], ["1e2", ""], ["1.0", ""], ["9223372036854775808", ""],
    ["18446744073709551616", ""]]) {
    await h.submitCanonical(start, end);
    assert.equal(h.calls.length, before);
    assert.match(h.text(), /canonical non-negative owner-monotonic microseconds/);
  }
  await h.submitCanonical("", "200");
  assert.equal(h.calls.at(-1).path, "/history/usage/canonical?end=200");
  await h.submitCanonical("100", "");
  assert.equal(h.calls.at(-1).path, "/history/usage/canonical?start=100");
  await h.submitCanonical("", "");
  assert.equal(h.calls.at(-1).path, "/history/usage/canonical");
});

test("canonical usage failures preserve the prior valid panel and show typed errors", async () => {
  for (const [failure, pattern] of [
    [{ httpStatus: 400, error: "bad_request" }, /Canonical usage request rejected \(400\)/],
    [{ httpStatus: 503, error: "service_unavailable" }, /Canonical usage unavailable \(503 or no response\)/],
    [canonicalUsage({ time_basis: "utc" }), /Canonical usage response malformed/]]) {
    let reads = 0;
    const h = await canonicalHarness(c => {
      if (!c.path.startsWith("/history/usage/canonical")) return undefined;
      return ++reads === 1 ? canonicalUsage({ volume_ul: "111" }) : failure;
    });
    assert.match(h.text(), /111 uL/);
    await h.submitCanonical("", "200");
    assert.match(h.text(), /111 uL/);
    assert.match(h.text(), pattern);
  }
});

test("late canonical responses cannot replace a reloaded canonical panel", async () => {
  let release, reads = 0;
  const h = await canonicalHarness(c => {
    if (!c.path.startsWith("/history/usage/canonical")) return undefined;
    ++reads;
    if (reads === 1) return canonicalUsage({ volume_ul: "111" });
    if (reads === 2) return new Promise(resolve => { release = resolve; });
    return canonicalUsage({ volume_ul: "999" });
  });
  assert.match(h.text(), /111 uL/);
  const old = h.submitCanonical("", "200");
  await flush();
  const signal = h.calls.at(-1).options.signal;
  await vm.runInContext("loadHistory()", h.context);
  assert.equal(signal.aborted, true);
  assert.match(h.text(), /999 uL/);
  release(canonicalUsage({ volume_ul: "111" }));
  await old;
  assert.match(h.text(), /999 uL/);
  assert.doesNotMatch(h.text(), /111 uL/);
});

test("canonical usage data never changes scalar totals or mixes units", async () => {
  const h = await canonicalHarness(() => canonicalUsage({ volume_ul: "123456789" }));
  assert.match(h.text(), /Canonical retained volume \(uL\)\n123456789 uL/);
  assert.match(h.text(), /Total\n300 ml/);
  assert.match(h.text(), /Operations\n2/);
  await h.submitCanonical("", "200");
  assert.match(h.text(), /Total\n300 ml/);
  assert.doesNotMatch(h.text(), /123456789 ml/);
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

test("operation filters build one exact query and render applied, bounded, non-UTC evidence", async () => {
  const h = await harness(filteredHistory());
  await h.applyFilters(filterArgs({ "owner-history-filter-zone": "9007199254740993",
    "owner-history-filter-trigger": "2", "owner-history-filter-outcome": "4",
    "owner-history-filter-start": "0", "owner-history-filter-end": "100" }));
  const filtered = h.calls.filter(c => c.path.includes("zone_id="));
  assert.equal(filtered.length, 1);
  assert.equal(filtered[0].path,
    "/operations/history?offset=0&zone_id=9007199254740993&trigger=2&outcome=4&start=0&end=100");
  assert.equal(filtered[0].options.method, undefined);
  assert.match(h.text(), /Applied operation filters/);
  assert.match(h.text(), /Zone ID \(exact decimal\)=9007199254740993/);
  assert.match(h.text(), /Accepted-time range \[start,end\)=\[0,100\)/);
  assert.match(h.text(), /not UTC\./);
  assert.match(h.text(), /limit=8, scanned=6, matched=6, retained_gap=true, complete=false/);
  assert.match(h.text(), /matching operations in the bounded projection displayed/);
});

test("filtered continuation preserves the same filters and generation", async () => {
  const h = await harness(filteredHistory());
  await h.applyFilters(filterArgs({ "owner-history-filter-zone": "9007199254740993",
    "owner-history-filter-trigger": "2", "owner-history-filter-outcome": "4",
    "owner-history-filter-start": "0", "owner-history-filter-end": "100" }));
  await h.click("Load more retained operations");
  assert.equal(h.calls.at(-1).path, "/operations/history?offset=4&generation=" + generation +
    "&zone_id=9007199254740993&trigger=2&outcome=4&start=0&end=100");
  assert.match(h.text(), /6 \/ 6/);
  assert.equal(h.button("Load more retained operations").disabled, true);
});

test("changing a filter discards the previous generation and restarts from offset 0", async () => {
  const h = await harness(filteredHistory());
  await h.applyFilters(filterArgs({ "owner-history-filter-zone": "9007199254740993" }));
  await h.applyFilters(filterArgs({ "owner-history-filter-trigger": "3" }));
  const latest = h.calls.filter(c => c.path.startsWith("/operations/history")).at(-1).path;
  assert.equal(latest, "/operations/history?offset=0&trigger=3");
  assert.doesNotMatch(latest, /generation=/);
  assert.match(h.text(), /Trigger=Maintenance/);
});

test("operation filter labels localize without changing draft, committed queries or exports", async () => {
  const h = await harness(filteredHistory());
  const select = name => h.all().find(n => n.id === "owner-history-filter-" + name);
  const labels = (name, expected) => {
    const options = select(name).children;
    assert.deepEqual(options.map(o => o.value), ["", ...expected.map((_, i) => String(i))]);
    assert.deepEqual(options.slice(1).map(o => o.textContent), expected);
  };
  labels("trigger", ["Schedule", "Moisture", "Manual", "Maintenance", "Self-test", "Update"]);
  labels("outcome", ["Pending", "Success (recorded)", "Cancelled", "Failed", "Uncertain"]);
  await h.applyFilters(filterArgs({ "owner-history-filter-trigger": "2", "owner-history-filter-outcome": "4" }));
  assert.match(h.text(), /Trigger=Manual; Outcome=Uncertain/);
  select("trigger").value = "0"; select("outcome").value = "1";
  vm.runInContext('setLocale("ru")', h.context);
  await vm.runInContext("loadHistory()", h.context);
  labels("trigger", ["Расписание", "Влажность", "Вручную", "Обслуживание", "Самотест", "Обновление"]);
  labels("outcome", ["Ожидает", "Успех (записан)", "Отменено", "Ошибка", "Неопределённо"]);
  assert.equal(select("trigger").value, "0"); assert.equal(select("outcome").value, "1");
  assert.match(h.text(), /Вручную/); assert.match(h.text(), /Неопределённо/);
  const translate = key => vm.runInContext(`t(${JSON.stringify(key)})`, h.context);
  const summary = h.all().find(n => n.textContent.startsWith(translate("history_filters_applied") + ":"));
  assert.ok(summary.textContent.includes(translate("history_filters_trigger") + "=Вручную"));
  assert.ok(summary.textContent.includes(translate("history_filters_outcome") + "=Неопределённо"));
  const paths = () => h.calls.filter(c => c.path.startsWith("/operations/history")).map(c => c.path);
  assert.equal(paths().at(-1), "/operations/history?offset=0&trigger=2&outcome=4");
  await h.click(translate("history_owner_more"));
  assert.equal(paths().at(-1), "/operations/history?offset=4&generation=" + generation + "&trigger=2&outcome=4");
  for (const format of ["json", "csv"]) {
    await h.click(translate("history_owner_prepare_" + format));
    assert.deepEqual(paths().slice(-2), [
      "/operations/history?offset=0&trigger=2&outcome=4&generation=" + generation,
      "/operations/history?offset=4&generation=" + generation + "&trigger=2&outcome=4"]);
    const body = await h.blobs.get(h.download().href).text();
    if (format === "json") {
      const data = JSON.parse(body);
      assert.deepEqual(JSON.parse(data.filters), { zone_id: null, trigger: "2", outcome: "4", start: null, end: null });
      assert.equal(data.entries[0].trigger, 2); assert.equal(data.entries[0].outcome, 4);
      assert.equal(data.time_basis, "per_operation_monotonic_us_not_utc");
    } else {
      assert.match(body, /""trigger"":""2""/);
      assert.match(body, /""outcome"":""4""/);
      assert.match(body, /"20","9007199254740993","2","10","4"/);
      assert.match(body, /per_operation_monotonic_us_not_utc/);
    }
  }
  vm.runInContext('setLocale("en")', h.context);
  await vm.runInContext("loadHistory()", h.context);
  assert.equal(select("trigger").value, "0"); assert.equal(select("outcome").value, "1");
  assert.match(h.text(), /Trigger=Manual; Outcome=Uncertain/);
});

test("invalid operation filter values are refused locally without any request", async () => {
  for (const [name, value, pattern] of [
    ["owner-history-filter-zone", "0", /exact nonzero decimal zone ID/],
    ["owner-history-filter-zone", "01", /exact nonzero decimal zone ID/],
    ["owner-history-filter-zone", "1e3", /exact nonzero decimal zone ID/],
    ["owner-history-filter-start", "9223372036854775807", /monotonic start time below/],
    ["owner-history-filter-end", "1.5", /monotonic end time below/]]) {
    const h = await harness(filteredHistory()), before = h.calls.length;
    await h.applyFilters(filterArgs({ [name]: value }));
    assert.equal(h.calls.length, before);
    assert.match(h.text(), pattern);
    assert.equal(h.all().filter(n => n.tag === "tbody").at(-1).children.length, 4);
  }
});

test("an inverted monotonic range is refused locally", async () => {
  const h = await harness(filteredHistory()), before = h.calls.length;
  await h.applyFilters(filterArgs({ "owner-history-filter-start": "200", "owner-history-filter-end": "100" }));
  assert.equal(h.calls.length, before);
  assert.match(h.text(), /must not be greater than the end/);
});

test("an empty filtered page reports bounded no-match rather than complete history", async () => {
  const h = await harness(filteredHistory((c, query) => filteredData(query, 0, {
    total_projected: 0, retained_highwater_id: "20", entries: [], next_offset: null,
    scan: { scope: "bounded_recent_projection", limit: 8, scanned: 6, matched: 0,
      truncated: false, retained_gap: true, complete: false } })));
  await h.applyFilters(filterArgs({ "owner-history-filter-zone": "9007199254740993" }));
  assert.match(h.text(), /No matching records in the bounded recent projection/);
  assert.match(h.text(), /does not prove history is complete or that no operation ever happened/);
  assert.match(h.text(), /complete=false/);
  assert.equal(h.button("Load more retained operations").disabled, true);
});

test("a failed filter query preserves prior rows and never looks like an empty success", async () => {
  const h = await harness(filteredHistory(() => ({ httpStatus: 503, error: "filtered_unavailable" })));
  assert.match(h.text(), /4 \/ 6/);
  await h.applyFilters(filterArgs({ "owner-history-filter-zone": "9007199254740993" }));
  assert.equal(h.all().filter(n => n.tag === "tbody").at(-1).children.length, 4);
  assert.match(h.text(), /filtered_unavailable/);
  assert.match(h.text(), /previous rows and scope remain displayed/);
  assert.match(h.text(), /displayed rows still belong to the previous scope/);
  assert.equal(h.button("Load more retained operations").disabled, true);
  assert.equal(h.button("Prepare recent JSON").disabled, true);
});

test("a stale filtered generation is surfaced as a conflict, not an empty page", async () => {
  const h = await harness(filteredHistory((c, query) =>
    query.get("offset") === "0" ? undefined : { httpStatus: 409, error: "snapshot_changed" }));
  await h.applyFilters(filterArgs({ "owner-history-filter-zone": "9007199254740993" }));
  await h.click("Load more retained operations");
  assert.match(h.text(), /Previous pages were discarded/);
  assert.equal(h.all().filter(n => n.tag === "tbody").at(-1).children.length, 0);
});

test("filtered evidence must echo the requested filters and bounded scan", async () => {
  const h = await harness(filteredHistory((c, query) => filteredData(query, 0, {
    filters: { zone_id: null, trigger: null, outcome: null, applied: true } })));
  await h.applyFilters(filterArgs({ "owner-history-filter-zone": "9007199254740993" }));
  assert.match(h.text(), /Invalid filtered owner history snapshot/);
  assert.equal(h.all().filter(n => n.tag === "tbody").at(-1).children.length, 4);
});

test("usage distinguishes an empty retained source from a known-zero subtotal", async () => {
  const empty = usage(100, 200, { total_ml: 0, count: 0, min_ml: 0, max_ml: 0, mean_ml: 0,
    coverage: { ...usage(100, 200).coverage, retained_count: 0, watering_count: 0,
      unknown_time_count: 0, invalid_sample_count: 0, gaps: 0 } });
  const h = await usageHarness(c => c.path.includes("start=100") ? empty : undefined);
  await h.submitUsage("100", "200");
  assert.match(h.text(), /No retained watering scalars/);
  assert.doesNotMatch(h.text(), /0 ml/);
  const partial = await usageHarness(c => c.path.includes("start=100") ? usage(100, 200) : undefined);
  await partial.submitUsage("100", "200");
  assert.match(partial.text(), /partial subtotal/);
  assert.match(partial.text(), /not total consumption/);
});

test("filtered export freezes the filter scope and continues with the pinned filters", async () => {
  const h = await harness(filteredHistory());
  await h.applyFilters({ "owner-history-filter-zone": "9007199254740993" });
  await h.click("Prepare recent JSON");
  const data = JSON.parse(await h.blobs.get(h.download().href).text());
  assert.equal(data.total_projected, 6);
  assert.equal(data.filters, JSON.stringify({ zone_id: "9007199254740993", trigger: null,
    outcome: null, start: null, end: null }));
  assert.equal(data.filter_time_basis, "not_applied");
  assert.equal(data.exported_count, 6);
  const continuation = h.calls.findLast(c => c.path.startsWith("/operations/history?offset=4"));
  assert.ok(continuation.path.includes("zone_id=9007199254740993"));
  assert.ok(continuation.path.includes("generation=" + generation));
  assert.equal(h.calls.some(c => c.options.method), false);
});
