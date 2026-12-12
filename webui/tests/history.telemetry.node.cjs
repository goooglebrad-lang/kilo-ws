const { test } = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");

class Element {
  constructor(tag) { this.tag = tag; this.children = []; this.listeners = {}; this.textContent = ""; }
  appendChild(child) { this.children.push(child); return child; }
  setAttribute(key, value) { this[key] = value; }
  addEventListener(name, fn) { this.listeners[name] = fn; }
  set innerHTML(value) { this.children = []; }
  get innerHTML() { return ""; }
}
const bucket = (t, patch = {}) => ({ t, count: 2, gaps: 1, min: 0, max: 4, mean: 2, ...patch });
const range = (start, end, anchor = "caller_supplied", patch = {}) => ({
  start, end, basis: "utc_epoch_s", start_inclusive: true, end_exclusive: true, anchor, ...patch });
const coverage = (patch = {}) => ({
  source: "hot", retained: 8, capacity: 64, matching: 4, evicted: 0, gaps: 1,
  wrapped: false, ring_exhausted: false, unknown_time: 3, invalid_samples: 0,
  unreadable_slots: 0, empty_slots: 56, complete: false,
  qualification: "retained_only_not_complete_history", ...patch });
const sensorCoverage = (patch = {}) => ({
  source: "rolling_sensor_ring", retained: null, capacity: null, ring_exhausted: "unknown",
  complete: false, qualification: "rolling_window_only_not_full_history",
  retention_metadata: "unsupported_sensor_source_exposes_no_counters", ...patch });
const sensorCounters = (patch = {}) => sensorCoverage({
  retained: 12, capacity: 4096, ring_exhausted: false,
  retention_metadata: "bounded_sensor_ring_source_counters", ...patch });
const series = (patch = {}) => ({
  kind: "history_channel", channel: "any", quantity: "unclassified_scalar",
  canonical_unit: null, conversion: "unsupported_no_canonical_unit",
  calibration: "unsupported_no_calibration_revision", interchangeable: false, ...patch });
const sensorSeries = (patch = {}) => ({
  kind: "device_sensor", device: "VC-0001", parameter: "moisture",
  quantity: "soil_moisture_fraction", canonical_unit: "percent",
  conversion: "identity", calibration: "unsupported_no_calibration_revision",
  interchangeable: false, ...patch });
const evidence = (patch = {}) => {
  const data = { bucket_sec: 300, range: range(0, 3600), coverage: coverage(),
    series: series(), uncertain: 3, buckets: [bucket(0), bucket(300)], ...patch };
  if (!patch.bucket_bounds) {
    const total = Math.ceil((data.range.end - data.range.start) / data.bucket_sec);
    data.bucket_bounds = { total, returned: Array.isArray(data.buckets) ? data.buckets.length : 0,
      truncated: total > (data.device ? 64 : 16) };
  }
  return data;
};
const sensorEvidence = (patch = {}) => evidence({ device: "VC-0001", sensor: "moisture",
  coverage: sensorCoverage(), series: sensorSeries(), ...patch });
const paginatedEvidence = (url, patchFor = () => ({})) => {
  const query = new URL(url, "http://example.test").searchParams;
  const width = Number(query.get("bucket")), end = Number(query.get("end"));
  const token = query.get("range");
  const start = token ? end - Number(/^rolling_([0-9]+)s$/.exec(token)[1]) : Number(query.get("start"));
  const device = query.get("device") || "";
  const capacity = device ? 64 : 16;
  const total = Math.ceil((end - start) / width);
  const offset = query.has("bucket_offset") ? Number(query.get("bucket_offset")) : 0;
  const remaining = total - offset;
  const truncated = remaining > capacity;
  const count = Math.max(0, Math.min(capacity, remaining));
  const buckets = Array.from({ length: count }, (_, i) =>
    bucket(start + (offset + i) * width, patchFor(offset, i)));
  const bucketBounds = { total, returned: buckets.length, truncated };
  if (offset > 0) {
    bucketBounds.offset = offset;
    bucketBounds.next_offset = truncated ? offset + capacity : null;
  }
  return evidence({ bucket_sec: width,
    range: range(start, end, token ? "rolling_end" : "caller_supplied"),
    buckets, bucket_bounds: bucketBounds,
    ...(device ? { device, sensor: query.get("sensor"), coverage: sensorCoverage(), series: sensorSeries() } : {}) });
};
const catalog = (ranges = [
  { id: "rolling_300s", kind: "rolling", seconds: 300, supported: true },
  { id: "rolling_3600s", kind: "rolling", seconds: 3600, supported: true },
  { id: "rolling_86400s", kind: "rolling", seconds: 86400, supported: true },
  { id: "rolling_604800s", kind: "rolling", seconds: 604800, supported: true },
  { id: "rolling_300s", kind: "rolling", seconds: 300, supported: true },
  { id: "rolling_999s", kind: "rolling", seconds: 999, supported: false },
  { id: "calendar_day", kind: "calendar", seconds: null, supported: false },
]) => ({ schema: 1, ranges });
const calendarCatalog = () => catalog([
  { id: "rolling_300s", kind: "rolling", seconds: 300, supported: true },
  { id: "rolling_3600s", kind: "rolling", seconds: 3600, supported: true },
  { id: "rolling_86400s", kind: "rolling", seconds: 86400, supported: true },
  { id: "rolling_604800s", kind: "rolling", seconds: 604800, supported: true },
  { id: "calendar_day", kind: "calendar", seconds: null, supported: true, requires: "valid_controller_clock" },
  { id: "calendar_week", kind: "calendar", seconds: null, supported: true, requires: "valid_controller_clock" },
  { id: "calendar_month", kind: "calendar", seconds: null, supported: true, requires: "valid_controller_clock" },
  { id: "calendar_year", kind: "calendar", seconds: null, supported: true, requires: "valid_controller_clock" },
]);
const calendarRange = (token, patch = {}) => ({
  start: 1000000, end: 1003600, basis: "utc_epoch_s", start_inclusive: true,
  end_exclusive: true, anchor: "controller_local_fixed_offset",
  kind: "calendar", range: token, local_start: 1000000, local_end: 1003600,
  utc_offset_min: 0, time_basis: "controller_local_fixed_offset_not_utc", ...patch });
const calendarEvidence = (token = "calendar_day", patch = {}) => {
  const rangePatch = patch.range || {};
  const { range: _range, ...rest } = patch;
  const range = calendarRange(token, rangePatch);
  if (!rest.buckets) {
    const width = rest.bucket_sec ?? 300;
    const total = Math.ceil((range.end - range.start) / width);
    rest.buckets = Array.from({ length: Math.min(2, total) }, (_, i) =>
      bucket(range.start + i * width));
  }
  return evidence({ ...rest, range });
};
const calendarPage = (url, patchFor = () => ({})) => {
  const query = new URL(url, "http://example.test").searchParams;
  const width = Number(query.get("bucket")), token = query.get("range");
  const range = calendarRange(token);
  const device = query.get("device") || "";
  const capacity = device ? 64 : 16;
  const total = Math.ceil((range.end - range.start) / width);
  const offset = query.has("bucket_offset") ? Number(query.get("bucket_offset")) : 0;
  const remaining = total - offset;
  const truncated = remaining > capacity;
  const count = Math.max(0, Math.min(capacity, remaining));
  const buckets = Array.from({ length: count }, (_, i) =>
    bucket(range.start + (offset + i) * width, patchFor(offset, i)));
  const bucketBounds = { total, returned: buckets.length, truncated };
  if (offset > 0) {
    bucketBounds.offset = offset;
    bucketBounds.next_offset = truncated ? offset + capacity : null;
  }
  return evidence({ bucket_sec: width, range, buckets, bucket_bounds: bucketBounds });
};
const calendarHandler = extra => url => {
  if (url.includes("/telemetry/catalog")) return calendarCatalog();
  if (url.includes("/telemetry/current")) return currentValues();
  if (url.includes("range=calendar_")) {
    const token = new URL(url, "http://example.test").searchParams.get("range");
    return calendarEvidence(token);
  }
  return extra ? extra(url) : evidence();
};
const currentValues = (patch = {}) => ({
  uptime_s: 3600, battery_pct: 80, flow_ml_min: 12,
  capacity_pct: 50, level_valid: true, capacity_ml: 5000, water_ml: 2500,
  valid: { battery: true, flow: true, capacity: true }, ...patch });

function multiEvidence(pairs, options = {}) {
  const width = options.bucket_sec ?? 300;
  const rangeObj = options.calendar ?
    calendarRange(options.rangeToken ?? "calendar_day", options.rangePatch) :
    range(options.start ?? 0, options.end ?? 3600,
      options.rolling ? "rolling_end" : "caller_supplied", options.rangePatch);
  const offset = options.offset ?? 0;
  const capacity = 16;
  const total = Math.ceil((rangeObj.end - rangeObj.start) / width);
  const remaining = total - offset;
  const truncated = remaining > capacity;
  const count = Math.max(0, Math.min(capacity, remaining));
  const slotStart = rangeObj.start + offset * width;
  const series = pairs.map(([device, sensor], index) => {
    const buckets = Array.from({ length: count }, (_, i) => {
      const t = slotStart + i * width;
      if (options.gapIndex !== undefined && index === options.gapIndex && i === options.gapAt)
        return bucket(t, { count: 0, gaps: 3, min: 0, max: 0, mean: 0, quality: "gap_only" });
      if (options.patch) {
        const patched = options.patch(index, i, t);
        if (patched) return bucket(t, patched);
      }
      const base = 10 + index * 100;
      return bucket(t, { min: base, max: base + 8, mean: base + 4, quality: "measured" });
    });
    return {
      device, sensor,
      parameter: options.parameters ? options.parameters[index] : (index % 2 ? "vc.temp_mc" : "vc.moisture_pct"),
      unit: options.units ? options.units[index] : (index % 2 ? "millidegree_celsius" : "percent"),
      buckets, coverage: options.coverages ? options.coverages[index] : sensorCoverage(),
    };
  });
  const bounds = { total, returned: count, truncated };
  if (offset > 0) {
    bounds.offset = offset;
    bounds.next_offset = truncated ? offset + capacity : null;
  }
  return {
    series, range: rangeObj, bucket_sec: width, bucket_bounds: bounds,
    complete: false,
    time_basis: options.calendar ? "controller_local_fixed_offset_not_utc" : "utc_epoch_s",
  };
}

function multiHandler(options = {}) {
  return url => {
    if (url.includes("/telemetry/catalog")) return options.catalog ? options.catalog() : catalog();
    if (url.includes("/telemetry/current")) return currentValues();
    if (url.includes("/history/telemetry/series")) {
      if (options.before) {
        const held = options.before(url);
        if (held !== undefined) return held;
      }
      if (options.response) return options.response;
      const query = new URL(url, "http://example.test").searchParams;
      const pairs = (query.get("series") || "").split(",").filter(Boolean)
        .map(value => value.split(":"));
      const rangeToken = query.get("range");
      const width = Number(query.get("bucket"));
      const offset = query.has("bucket_offset") ? Number(query.get("bucket_offset")) : 0;
      if (rangeToken && rangeToken.startsWith("calendar_"))
        return multiEvidence(pairs, { ...options, calendar: true, rangeToken, bucket_sec: width, offset });
      const span = rangeToken ? Number(/^rolling_([0-9]+)s$/.exec(rangeToken)[1]) : null;
      const end = Number(query.get("end"));
      const start = span !== null ? end - span : Number(query.get("start"));
      return multiEvidence(pairs, { ...options, start, end, bucket_sec: width, offset,
        rolling: span !== null });
    }
    return options.fallback ? options.fallback(url) : evidence();
  };
}
const flush = async () => { for (let i = 0; i < 30; ++i) await Promise.resolve(); };

async function harness(handler) {
  const root = new Element("div"), calls = [], drawing = [], visibilityListeners = new Set();
  const blobs = new Map(), revoked = [];
  let urlId = 0;
  const ctx = new Proxy({}, { get: (_, method) => (...args) => drawing.push([method, ...args]), set: () => true });
  const context = vm.createContext({ AbortController, setTimeout, clearTimeout, console, Blob, API: "/api/v1",
    getComputedStyle: () => ({ width: "640px", height: "220px", boxSizing: "content-box" }),
    URL: { createObjectURL: blob => { const url = "blob:test/" + ++urlId; blobs.set(url, blob); return url; },
      revokeObjectURL: url => { revoked.push(url); blobs.delete(url); } },
    document: { hidden: false, createElement: tag => {
      const el = new Element(tag); if (tag === "canvas") {
        el.getContext = () => ctx;
        el.getBoundingClientRect = () => ({ left: 0, width: 640, height: 220 });
      } return el;
    },
    addEventListener: (name, fn) => { if (name === "visibilitychange") visibilityListeners.add(fn); },
    removeEventListener: (name, fn) => { if (name === "visibilitychange") visibilityListeners.delete(fn); } },
    apiResult: async result => {
      if (!result.ok) {
        const body = result.body;
        const error = new Error("HTTP " + result.status + (body && body.error ? ": " + body.error : ""));
        error.status = result.status; error.body = body; throw error;
      }
      return result.json();
    },
    fetch: async (url, options) => {
      calls.push({ url, options });
      let data = handler ? await handler(url) : undefined;
      if (data === undefined) data = url.includes("/telemetry/catalog") ? catalog() :
        url.includes("/telemetry/current") ? currentValues() : evidence();
      return { ok: !data.httpStatus, status: data.httpStatus || 200,
        body: data.error ? { error: data.error } : null, json: async () => data };
    },
  });
  for (const file of ["i18n.js", "components/chart.js", "sections/history.js"])
    vm.runInContext(fs.readFileSync(path.join(__dirname, "..", "js", file), "utf8"), context);
  context.root = root;
  vm.runInContext("renderHistoryShell(root)", context);
  await context.loadTelemetryCatalog();
  await context.loadChart();
  const all = () => { const result = []; const visit = n => { result.push(n); n.children.forEach(visit); }; visit(root); return result; };
  const byId = id => all().find(n => n.id === id);
  return { context, calls, drawing, all, byId, visibilityListeners, blobs, revoked,
    text: () => all().map(n => n.textContent).join("\n"),
    run: script => vm.runInContext(script, context),
    canvas: () => all().find(n => n.tag === "canvas"),
    status: () => all().find(n => n.id === "history-chart-status"),
    downloadStatus: () => all().find(n => n.id === "history-download-status"),
    downloadLink: () => all().find(n => n.id === "history-download-link"),
    download: async format => {
      const button = all().find(n => n.id === "history-download-" + format);
      assert.ok(button, format + " download button");
      assert.equal(button.disabled, false);
      await button.listeners.click();
      await flush();
      return all().find(n => n.id === "history-download-link");
    },
    rangeSelect: () => all().find(n => n.id === "history-range"),
    switchMode: async mode => { await context.setHistoryMode(mode); await flush(); },
    setHidden: hidden => {
      context.document.hidden = hidden;
      for (const listener of visibilityListeners) listener();
    },
    selectRange: async (value, fields = {}) => {
      const select = all().find(n => n.id === "history-range");
      select.value = value;
      if (select.listeners.change) select.listeners.change();
      for (const id of ["start", "end", "bucket"])
        if (fields[id] !== undefined) all().find(n => n.id === id).value = fields[id];
      const form = all().find(n => n.tag === "form" &&
        n.children.some(child => child.select && child.select.id === "history-range"));
      await form.listeners.submit({ preventDefault() {} });
    },
    seriesMode: async mode => {
      const button = byId("history-series-mode-" + mode);
      assert.ok(button, mode + " series mode button");
      await button.listeners.click();
      await flush();
    },
    seriesRows: () => byId("history-series-rows").children,
    setPairs: async pairs => {
      for (;;) {
        const rows = byId("history-series-rows").children;
        if (rows.length >= pairs.length) break;
        byId("history-series-add").listeners.click();
        await flush();
      }
      const rows = byId("history-series-rows").children;
      rows.forEach((row, index) => {
        if (!pairs[index]) return;
        row.fields.device.input.value = pairs[index][0];
        row.fields.sensor.input.value = pairs[index][1];
      });
    },
    addSeries: async () => {
      byId("history-series-add").listeners.click();
      await flush();
    },
    removeSeries: async index => {
      byId("history-series-rows").children[index].fields.remove.listeners.click();
      await flush();
    },
    loadSeries: async () => {
      byId("history-series-load").listeners.click();
      await flush();
    },
    loadSeriesMore: async () => {
      byId("history-series-more").listeners.click();
      await flush();
    } };
}

test("telemetry table exposes buckets, quality, accessible headers and qualified metadata", async () => {
  const h = await harness();
  assert.equal(h.status().role, "status");
  assert.equal(h.canvas()["aria-describedby"], h.status().id);
  assert.equal(h.canvas().hidden, false);
  assert.equal(h.all().filter(n => n.tag === "th" && n.scope === "col").length, 8);
  assert.match(h.text(), /equivalent chart data/);
  assert.match(h.text(), /visible loaded bucket window/);
  assert.match(h.text(), /Whiskers show bucket minimum\/maximum/);
  assert.match(h.text(), /reported integer mean, not raw samples/);
  assert.match(h.text(), /Uncertain-time samples: 3/);
  assert.match(h.text(), /may mix sources/);
  assert.match(h.text(), /Coverage is retained-only \(complete=false\)/);
  assert.match(h.text(), /end-exclusive/);
  assert.match(h.text(), /Coverage qualification\nretained_only_not_complete_history/);
  assert.deepEqual(h.all().find(n => n.tag === "tbody").children[0].children.map(n => n.textContent),
    ["0", "300", "2", "1", "unknown", "0", "4", "2"]);
});

test("successful empty and gap-only buckets are distinct from failed or malformed queries", async () => {
  for (const buckets of [[], [bucket(0, { count: 0, gaps: 4, min: 0, max: 0, mean: 0 })]]) {
    const h = await harness(() => evidence({ buckets }));
    assert.match(h.text(), /No measured samples/); assert.doesNotMatch(h.text(), /query unavailable/);
    assert.equal(h.canvas().hidden, true);
    if (buckets.length) assert.match(h.text(), /Unknown \(no samples\)/);
  }
  for (const response of [{ httpStatus: 503 }, {}, evidence({ buckets: null }),
    evidence({ buckets: [bucket(0, { mean: "2" })] }), evidence({ buckets: [bucket(0, { gaps: -1 })] }),
    evidence({ buckets: [bucket(0), bucket(0)] }), evidence({ buckets: [bucket(1)] }),
    evidence({ bucket_sec: 100 }), evidence({ uncertain: -1 }), evidence({ buckets: Array(17).fill(bucket(0)) }),
    evidence({ coverage: coverage({ complete: true }) }), evidence({ coverage: coverage({ retained: 65 }) }),
    evidence({ bucket_bounds: { total: 12, returned: 1, truncated: false } }),
    evidence({ range: range(0, 3600, "rolling_end") })]) {
    const h = await harness(() => response);
    assert.match(h.text(), /query unavailable; this is not evidence of empty data/);
    assert.doesNotMatch(h.text(), /No measured samples/);
    assert.equal(h.canvas().hidden, true); assert.equal(h.all().some(n => n.tag === "table"), false);
  }
});

test("sensor query encodes identity, rejects scalar fallback and permits unknown uncertainty", async () => {
  const h = await harness(url => url.includes("/telemetry/catalog") ? catalog() :
    url.includes("device=") ? sensorEvidence({ uncertain: undefined }) : evidence());
  await h.context.loadChart(0, 3600, 300, "VC-0001", "moisture");
  assert.match(h.calls.at(-1).url, /device=VC-0001&sensor=moisture/);
  assert.match(h.text(), /Device\/sensor series: VC-0001 \/ moisture/);
  assert.match(h.text(), /Uncertain-time samples: Unknown/);
  assert.match(h.text(), /Ring exhausted\nunknown/);
  assert.match(h.text(), /unsupported_sensor_source_exposes_no_counters/);
  const fallback = await harness();
  await fallback.context.loadChart(0, 3600, 300, "VC-0001", "moisture");
  assert.match(fallback.text(), /Invalid or mismatched/);
});

test("sensor coverage accepts bounded ring counters and still qualifies the window", async () => {
  const h = await harness(() => sensorEvidence({
    coverage: sensorCounters({ retained: 12, capacity: 4096, ring_exhausted: true }) }));
  await h.context.loadChart(0, 3600, 300, "VC-0001", "moisture");
  assert.match(h.text(), /Retained \/ capacity\n12 \/ 4096/);
  assert.match(h.text(), /Ring exhausted\ntrue/);
  assert.match(h.text(), /bounded_sensor_ring_source_counters/);
  assert.match(h.text(), /Complete history\nfalse/);
  assert.match(h.text(), /rolling_window_only_not_full_history/);
  assert.doesNotMatch(h.text(), /query unavailable/);
});

test("sensor coverage is fail-closed on missing, negative or over-capacity counters", async () => {
  for (const coverage of [
    sensorCounters({ retained: undefined }),
    sensorCounters({ capacity: undefined }),
    sensorCounters({ retained: -1 }),
    sensorCounters({ capacity: 0 }),
    sensorCounters({ retained: 13, capacity: 12 }),
    sensorCounters({ ring_exhausted: "unknown" }),
    sensorCounters({ retention_metadata: "unsupported_sensor_source_exposes_no_counters" }),
    sensorCoverage({ retention_metadata: "bounded_sensor_ring_source_counters" }),
    sensorCoverage({ retention_metadata: undefined }),
  ]) {
    const h = await harness(() => sensorEvidence({ coverage }));
    await h.context.loadChart(0, 3600, 300, "VC-0001", "moisture");
    assert.match(h.text(), /query unavailable; this is not evidence of empty data/);
    assert.equal(h.canvas().hidden, true);
  }
});

test("invalid chart parameters are refused before a request", async () => {
  const h = await harness(), count = h.calls.length;
  for (const args of [[0, 0, 300], [0, 100, 0], [NaN, 100, 1], [0, 100, 1.5]]) {
    await h.context.loadChart(...args); assert.equal(h.calls.length, count);
    assert.match(h.text(), /query unavailable/);
  }
});

test("new queries and navigation discard pending telemetry without stale success or failure", async () => {
  let release;
  const h = await harness(url => url.includes("/telemetry/catalog") ? catalog() :
    url.includes("start=300") ? new Promise(resolve => { release = resolve; }) : evidence());
  const old = h.context.loadChart(300, 3600, 300); await Promise.resolve();
  const signal = h.calls.at(-1).options.signal;
  await h.context.loadChart(); assert.equal(signal.aborted, true);
  release({ httpStatus: 503 }); await old; assert.match(h.text(), /query succeeded/);
  const leaving = h.context.loadChart(300, 3600, 300); await Promise.resolve();
  h.context.leaveHistory(); release(evidence({ buckets: [bucket(300)] })); await leaving;
  assert.match(h.text(), /Loading telemetry/); assert.equal(h.canvas().hidden, true);
});

test("chart uses timestamp spacing and breaks across omitted and explicit empty buckets", async () => {
  const h = await harness(() => evidence({ buckets: [bucket(0), bucket(300), bucket(900), bucket(1200, { count: 0 }), bucket(1500)] }));
  const points = h.drawing.filter(([op]) => op === "arc");
  assert.deepEqual(points.map(p => p[1]), [30, 146, 378, 610]);
  const meanPathStart = h.drawing.findIndex(([op]) => op === "fillText") + 2;
  const whiskerEnd = h.drawing.findIndex(([op], i) => i >= meanPathStart && op === "stroke");
  const bluePath = h.drawing.slice(whiskerEnd + 1);
  assert.equal(bluePath.filter(([op]) => op === "lineTo").length, 1);
  assert.equal(h.drawing.flat().some(v => typeof v === "number" && !Number.isFinite(v)), false);
});

test("chart scales to bucket extrema and plots min/max independently of means", async () => {
  const h = await harness(() => evidence({ buckets: [
    bucket(0, { min: -10, max: 30, mean: 0 }),
    bucket(300, { min: 0, max: 10, mean: 5 }),
  ] }));
  assert.deepEqual(h.drawing.filter(([op]) => op === "fillText").map(p => p[1]), ["30", "-10"]);
  assert.deepEqual(h.drawing.filter(([op]) => op === "arc").map(p => p.slice(1, 3)), [[30, 150], [610, 130]]);
  const firstLabel = h.drawing.findIndex(([op]) => op === "fillText");
  const whiskers = h.drawing.slice(firstLabel + 2);
  assert.deepEqual(whiskers.slice(1, 7), [
    ["moveTo", 30, 30], ["lineTo", 30, 190],
    ["moveTo", 26, 30], ["lineTo", 34, 30],
    ["moveTo", 26, 190], ["lineTo", 34, 190],
  ]);
  assert.deepEqual(h.all().find(n => n.tag === "tbody").children[0].children.slice(5).map(n => n.textContent),
    ["-10", "30", "0"]);
});

test("constant singleton and empty buckets never create nonfinite coordinates or invented extrema", async () => {
  for (const buckets of [[bucket(0, { min: -4, max: -4, mean: -4 })],
    [bucket(0, { count: 0, min: 0, max: 0, mean: 0 }), bucket(300, { min: 2, max: 2, mean: 2 })]]) {
    const h = await harness(() => evidence({ buckets }));
    assert.equal(h.drawing.flat().some(v => typeof v === "number" && !Number.isFinite(v)), false);
    assert.equal(h.drawing.filter(([op]) => op === "arc").length, 1);
    const labels = h.drawing.filter(([op]) => op === "fillText").map(p => p[1]);
    assert.deepEqual(labels, buckets.length === 1 ? ["-4", "-4"] : ["2", "2"]);
    if (buckets.length === 1) assert.equal(h.drawing.find(([op]) => op === "arc")[1], 320);
  }
});

test("bucket table remains available when Canvas has no drawing context", async () => {
  const h = await harness(); h.canvas().getContext = () => null;
  await h.context.loadChart();
  assert.match(h.text(), /query succeeded/); assert.ok(h.all().some(n => n.tag === "table"));
});

test("catalog offers only declared supported rolling ranges and never calendar ranges", async () => {
  const h = await harness();
  const options = h.rangeSelect().children;
  assert.deepEqual(options.map(o => o.value),
    ["", "rolling_300s", "rolling_3600s", "rolling_86400s", "rolling_604800s"]);
  assert.deepEqual(options.map(o => o.textContent).slice(1), [
    "rolling_300s (300 s)", "rolling_3600s (3600 s)",
    "rolling_86400s (86400 s)", "rolling_604800s (604800 s)"]);
  assert.equal(options.some(o => /calendar/.test(o.value) || /calendar/.test(o.textContent)), false);
  assert.match(h.text(), /Only rolling ranges declared supported by the telemetry catalog are offered/);
  assert.equal(h.calls.some(c => c.url.includes("/telemetry/current")), false);
});

test("rolling query derives half-open range from the end anchor and keeps the same bucket table", async () => {
  const h = await harness(url => {
    if (url.includes("/telemetry/catalog")) return catalog();
    if (url.includes("range=rolling_300s"))
      return evidence({ bucket_sec: 100, range: range(1000, 1300, "rolling_end"),
        buckets: [bucket(1000), bucket(1100), bucket(1200)] });
    return evidence();
  });
  await h.selectRange("rolling_300s", { start: "0", end: "1300", bucket: "100" });
  const call = h.calls.at(-1);
  assert.match(call.url, /range=rolling_300s&end=1300&bucket=100/);
  assert.doesNotMatch(call.url, /start=/);
  assert.match(h.text(), /\[1000, 1300\) utc_epoch_s/);
  assert.match(h.text(), /end-exclusive/);
  assert.match(h.text(), /Range anchor\nrolling_end/);
  assert.match(h.text(), /Bucket bounds \(total \/ returned \/ truncated\)\n3 \/ 3 \/ false/);
  assert.equal(h.all().find(n => n.tag === "tbody").children.length, 3);
  assert.equal(h.rangeSelect().value, "rolling_300s");
  assert.equal(h.all().find(n => n.id === "start").disabled, true);
});

test("coverage and bucket bounds expose eviction, wrapping, incompleteness and truncation", async () => {
  const truncated = evidence({ range: range(0, 604800, "rolling_end"), bucket_sec: 1,
    buckets: [bucket(0, { count: 0, gaps: 0, min: 0, max: 0, mean: 0 })],
    coverage: coverage({ retained: 64, capacity: 64, matching: 0, evicted: 6, gaps: 2,
      wrapped: true, ring_exhausted: true, unknown_time: 4, invalid_samples: 1,
      unreadable_slots: 1, empty_slots: 0 }) });
  const h = await harness(url => url.includes("/telemetry/catalog") ? catalog() :
    url.includes("range=rolling_604800s") ? truncated : evidence());
  await h.selectRange("rolling_604800s", { end: "604800", bucket: "1" });
  assert.match(h.text(), /No measured samples/);
  assert.match(h.text(), /Bucket bounds \(total \/ returned \/ truncated\)\n604800 \/ 1 \/ true/);
  assert.match(h.text(), /Retained \/ capacity\n64 \/ 64/);
  assert.match(h.text(), /Evicted\n6/);
  assert.match(h.text(), /Recorded gaps\n2/);
  assert.match(h.text(), /Ring wrapped\ntrue/);
  assert.match(h.text(), /Ring exhausted\ntrue/);
  assert.match(h.text(), /Complete history\nfalse/);
  assert.match(h.text(), /Bucket output is truncated/);
  assert.match(h.text(), /does not represent the full requested range/);
  assert.doesNotMatch(h.text(), /query unavailable/);
});

test("per-bucket quality is labelled and absent or unknown quality is never good", async () => {
  const h = await harness(() => evidence({ buckets: [
    bucket(0, { quality: "measured" }),
    bucket(300, { quality: "partial", gaps: 2 }),
    bucket(600, { quality: "gap_only", count: 0, gaps: 0 }),
    bucket(900, { quality: "mystery" }),
  ] }));
  const qualities = h.all().find(n => n.tag === "tbody").children.map(row => row.children[4].textContent);
  assert.deepEqual(qualities, ["measured", "partial", "gap only", "unknown"]);
  assert.doesNotMatch(qualities.join(" "), /good/i);
});

for (const [name, code, status, args, requiresRequest, message] of [
  ["unsupported range", "unsupported_range", 400, [null, 1300, 100, "", "", "rolling_120s"], true,
    /The requested range is not a declared supported rolling range/],
  ["range conflict", "range_conflict", 400, [1000, 1300, 100, "", "", "rolling_300s"], false,
    /cannot be combined with an explicit Start bound/],
  ["device/sensor pair", "device_sensor_pair_required", 400, [0, 3600, 300, "VC-0001", "", ""], false,
    /Device and sensor must be supplied together/],
  ["unsupported source", "telemetry_source_unsupported", 501, [0, 3600, 300, "VC-0001", "moisture", ""], true,
    /cannot serve the requested device\/sensor series/],
]) {
  test("typed outcome " + name + " is explicit and preserves the prior valid selection", async () => {
    let failure = null;
    const h = await harness(url => {
      if (url.includes("/telemetry/catalog")) return catalog();
      if (failure) return failure;
      return url.includes("device=") ? sensorEvidence() : evidence();
    });
    const priorRows = h.all().find(n => n.tag === "tbody").children.length;
    const priorStatus = h.status().textContent;
    const before = h.calls.length;
    failure = { httpStatus: status, error: code };
    await h.context.loadChart(...args);
    assert.match(h.text(), new RegExp(code));
    assert.match(h.text(), message);
    assert.match(h.text(), /previous valid chart and bucket table remain displayed/);
    assert.equal(h.all().find(n => n.tag === "tbody").children.length, priorRows);
    assert.equal(h.canvas().hidden, false);
    if (requiresRequest) {
      assert.equal(h.calls.length, before + 1);
      assert.doesNotMatch(h.calls.at(-1).url, /telemetry\/current/);
    } else {
      assert.equal(h.calls.length, before);
      assert.equal(priorStatus.length > 0, true);
    }
    failure = null;
    await h.context.loadChart(0, 3600, 300);
    assert.match(h.text(), /query succeeded/);
  });
}

const rollingHandler = extra => url => {
  if (url.includes("/telemetry/catalog")) return catalog();
  if (url.includes("/telemetry/current")) return currentValues();
  if (url.includes("range=rolling_")) {
    const query = new URL(url, "http://example.test").searchParams;
    const span = Number(/^rolling_([0-9]+)s$/.exec(query.get("range"))[1]);
    const end = Number(query.get("end")), width = Number(query.get("bucket"));
    const start = end - span, total = Math.ceil(span / width);
    const buckets = Array.from({ length: Math.min(2, total) }, (_, i) => bucket(start + i * width));
    const patch = { bucket_sec: width, range: range(start, end, "rolling_end"), buckets };
    return query.get("device") ? sensorEvidence(patch) : evidence(patch);
  }
  if (extra) return extra(url);
  return evidence();
};

test("view modes are ARIA radio controls with one active mode and History-only scales", async () => {
  const h = await harness(rollingHandler());
  const modes = ["history", "now", "table"].map(mode => h.byId("history-mode-" + mode));
  assert.ok(modes.every(Boolean));
  assert.deepEqual(modes.map(button => button.role), ["radio", "radio", "radio"]);
  assert.deepEqual(modes.map(button => button["aria-checked"]), ["true", "false", "false"]);
  assert.equal(h.byId("history-mode-group").role, "radiogroup");
  assert.equal(h.byId("history-scale-group").hidden, false);
  assert.equal(h.byId("history-scale-year").disabled, true);
  assert.equal(h.byId("history-scale-month").disabled, true);
  assert.equal(h.byId("history-scale-hour")["aria-disabled"], "false");
  assert.equal(h.byId("history-scale-day")["aria-pressed"], "false");
  assert.match(h.text(), /Year and Month are typed unsupported/);

  h.byId("history-mode-history").listeners.keydown({ key: "ArrowRight", preventDefault() {} });
  await flush();
  assert.deepEqual(["history", "now", "table"].map(mode => h.byId("history-mode-" + mode)["aria-checked"]),
    ["false", "true", "false"]);
  assert.equal(h.byId("history-scale-group").hidden, true);
  assert.equal(h.byId("history-range-field").hidden, true);
  assert.equal(h.byId("history-start-field").hidden, true);
  assert.equal(h.byId("history-end-field").hidden, true);
  h.context.leaveHistory();
  assert.equal(h.visibilityListeners.size, 0);
});

test("Now uses the smallest rolling window, shows LIVE, pauses on interaction and resumes explicitly", async () => {
  const h = await harness(rollingHandler());
  h.byId("bucket").value = "50";
  await h.switchMode("now");
  const rolling = h.calls.filter(call => call.url.includes("range=rolling_300s"));
  assert.equal(rolling.length, 1);
  assert.doesNotMatch(rolling[0].url, /start=/);
  assert.match(h.text(), /Applied rolling window: \[/);
  assert.equal(h.byId("history-now-live").textContent, "LIVE");
  assert.equal(h.byId("history-now-resume").hidden, true);
  assert.equal(h.byId("history-now-bar").hidden, false);
  assert.equal(h.byId("history-scale-group").hidden, true);
  assert.equal(h.byId("history-range-field").hidden, true);
  assert.equal(h.run("historyNowTimer !== null"), true);

  h.canvas().listeners.pointerdown({});
  assert.equal(h.byId("history-now-live").textContent, "PAUSED");
  assert.equal(h.byId("history-now-resume").hidden, false);
  assert.equal(h.run("historyNowTimer === null"), true);
  assert.match(h.text(), /paused live follow/);

  const before = h.calls.length;
  await h.byId("history-now-resume").listeners.click();
  await flush();
  assert.ok(h.calls.length > before);
  assert.equal(h.byId("history-now-live").textContent, "LIVE");
  assert.equal(h.run("historyNowTimer !== null"), true);
  h.context.leaveHistory();
  assert.equal(h.run("historyNowTimer === null"), true);
});

test("Now stops on hidden document or mode switch and late responses cannot overwrite a newer mode", async () => {
  let release;
  const h = await harness(url => {
    if (url.includes("/telemetry/catalog")) return catalog();
    if (url.includes("/telemetry/current")) return currentValues();
    if (url.includes("range=rolling_300s")) return new Promise(resolve => { release = resolve; });
    return evidence();
  });
  const pending = h.context.setHistoryMode("now");
  await flush();
  const rolling = h.calls.find(call => call.url.includes("range=rolling_300s"));
  assert.ok(rolling);
  assert.equal(rolling.options.signal.aborted, false);
  await h.switchMode("table");
  assert.equal(rolling.options.signal.aborted, true);
  const end = Number(new URL(rolling.url, "http://example.test").searchParams.get("end"));
  release(evidence({ bucket_sec: 300, range: range(end - 300, end, "rolling_end"),
    buckets: [bucket(end - 300)] }));
  await pending;
  await flush();
  assert.equal(h.byId("history-view-chart-panel").hidden, true);
  assert.equal(h.byId("history-table-panel").hidden, false);
  assert.match(h.text(), /Current values only from/);
  assert.equal(h.run("historyNowTimer === null"), true);

  const live = await harness(rollingHandler());
  await live.switchMode("now");
  assert.equal(live.run("historyNowTimer !== null"), true);
  live.setHidden(true);
  assert.equal(live.run("historyNowTimer === null"), true);
  live.setHidden(false);
  await flush();
  assert.equal(live.run("historyNowTimer !== null"), true);
  live.context.leaveHistory();
  assert.equal(live.run("historyNowTimer === null"), true);
  assert.equal(live.visibilityListeners.size, 0);
});

test("Table mode reads current values only, preserves unknowns and never exposes a range or scale", async () => {
  const h = await harness(url => {
    if (url.includes("/telemetry/catalog")) return catalog();
    if (url.includes("/telemetry/current")) return currentValues({ battery_pct: null,
      capacity_pct: 0, valid: { battery: false, flow: true, capacity: true } });
    return evidence();
  });
  await h.switchMode("table");
  assert.ok(h.calls.some(call => call.url.includes("/telemetry/current")));
  assert.equal(h.byId("history-view-chart-panel").hidden, true);
  assert.equal(h.byId("history-scale-group").hidden, true);
  assert.equal(h.byId("history-table-panel").hidden, false);
  assert.match(h.text(), /Current values only from/);
  const row = id => h.all().find(node => node.tag === "tr" && node["data-parameter"] === id);
  assert.equal(row("battery").children[1].textContent, "\u2014");
  assert.equal(row("battery").children[3].textContent, "unknown");
  assert.equal(row("capacity_pct").children[1].textContent, "0");
  assert.equal(row("capacity_pct").children[3].textContent, "known");
  assert.equal(row("uptime").children[1].textContent, "\u2014");
  assert.equal(row("uptime").children[3].textContent, "unknown");
  assert.match(h.byId("history-table-body").children[0].children[0].textContent, /Current values only from/);

  const bad = await harness(url => {
    if (url.includes("/telemetry/catalog")) return catalog();
    if (url.includes("/telemetry/current")) return currentValues({ uptime_s: -1 });
    return evidence();
  });
  await bad.switchMode("table");
  assert.match(bad.text(), /Invalid or mismatched current-values evidence/);
  assert.match(bad.text(), /not evidence of zero or unknown retained history/);
  assert.equal(bad.byId("history-table-body").children.length, 0);
});

test("History scale buttons change only the rolling range and preserve device/sensor parameters", async () => {
  const h = await harness(rollingHandler());
  h.byId("device").value = "VC-0001";
  h.byId("sensor").value = "moisture";
  h.byId("history-scale-hour").listeners.click();
  await flush();
  const call = h.calls.at(-1);
  assert.match(call.url, /range=rolling_3600s/);
  assert.match(call.url, /device=VC-0001/);
  assert.match(call.url, /sensor=moisture/);
  assert.equal(h.byId("device").value, "VC-0001");
  assert.equal(h.byId("sensor").value, "moisture");
  assert.equal(h.byId("history-scale-hour")["aria-pressed"], "true");
  assert.equal(h.byId("history-scale-day")["aria-pressed"], "false");
  assert.equal(h.byId("start").disabled, true);
  h.context.leaveHistory();
});

test("Table shows uptime only when the current projection qualifies it", async () => {
  const h = await harness(url => {
    if (url.includes("/telemetry/catalog")) return catalog();
    if (url.includes("/telemetry/current")) return currentValues({
      valid: { battery: true, flow: true, capacity: true, uptime: true } });
    return evidence();
  });
  await h.switchMode("table");
  const row = id => h.all().find(node => node.tag === "tr" && node["data-parameter"] === id);
  assert.equal(row("uptime").children[1].textContent, "3600");
  assert.equal(row("uptime").children[3].textContent, "known");
});

test("Chart Data CSV re-fetches every bucket page, validates continuation and is formula-safe with metadata", async () => {
  const h = await harness(url => {
    if (url.includes("/telemetry/catalog")) return catalog();
    return paginatedEvidence(url, (offset, i) => offset === 0 && i === 0 ?
      { min: -7, max: 5, mean: 0, quality: "measured" } : {});
  });
  await h.context.loadChart(0, 3000, 100);
  const link = await h.download("csv");
  assert.ok(link && link.href);
  assert.match(link.download,
    /^history-telemetry-history-0-3000-end-3000-bucket-100\.csv$/);
  const text = await h.blobs.get(link.href).text();
  assert.match(text, /"# query_range","\[0, 3000\)"/);
  assert.match(text, /"# query_range_basis","utc_epoch_s"/);
  assert.match(text, /"# end_exclusive","true"/);
  assert.match(text, /"# bucket_vs_raw","aggregated_buckets_not_raw_samples"/);
  assert.match(text, /"# coverage_complete","false"/);
  assert.match(text, /"# complete_history","false"/);
  assert.match(text, /"# quality_semantics","per_bucket_quality_reported_unknown_is_not_good"/);
  assert.match(text, /"# gap_semantics","per_bucket_and_coverage_gaps_reported_completeness_not_implied"/);
  const header = '"bucket_start","bucket_width","count","gaps","quality","min","max","mean"';
  const lines = text.trim().split("\r\n");
  const headerIndex = lines.indexOf(header);
  assert.notEqual(headerIndex, -1);
  assert.equal(lines.length - headerIndex - 1, 30);
  assert.match(text, /"'-7"/);
  assert.ok(h.calls.some(call => /bucket_offset=16/.test(call.url)));
  assert.equal(h.downloadStatus().textContent, "30 validated buckets ready as CSV.");
});

test("Chart Data JSON mirrors the frozen query, coverage, gaps and non-completeness", async () => {
  const h = await harness(url => {
    if (url.includes("/telemetry/catalog")) return catalog();
    return paginatedEvidence(url);
  });
  await h.context.loadChart(0, 3000, 100);
  const link = await h.download("json");
  assert.match(link.download, /^history-telemetry-history-0-3000-end-3000-bucket-100\.json$/);
  const file = JSON.parse(await h.blobs.get(link.href).text());
  assert.equal(file.schema, "irr.history.telemetry.chart-data.export.v1");
  assert.equal(file.mode, "history");
  assert.equal(file.live_state, null);
  assert.equal(file.query.start, 0);
  assert.equal(file.query.end, 3000);
  assert.equal(file.query.bucket_sec, 100);
  assert.equal(file.query.range_token, null);
  assert.equal(file.query.device, null);
  assert.equal(file.range.end_exclusive, true);
  assert.equal(file.bucket_total, 30);
  assert.equal(file.bucket_count, 30);
  assert.equal(file.page_count, 2);
  assert.equal(file.page_capacity, 16);
  assert.equal(file.complete_history, false);
  assert.equal(file.non_complete, true);
  assert.equal(file.coverage.complete, false);
  assert.equal(file.coverage.qualification, "retained_only_not_complete_history");
  assert.equal(file.buckets.length, 30);
  assert.deepEqual(Object.keys(file.buckets[0]),
    ["t", "width", "count", "gaps", "quality", "min", "max", "mean"]);
  assert.equal(file.buckets[0].width, 100);
});

test("Chart Data freezes the Now window and live state while live refreshes continue", async () => {
  let held = null;
  const h = await harness(url => {
    if (url.includes("/telemetry/catalog")) return catalog();
    if (url.includes("/telemetry/current")) return currentValues();
    if (url.includes("/history/telemetry")) {
      const query = new URL(url, "http://example.test").searchParams;
      const offset = query.has("bucket_offset") ? Number(query.get("bucket_offset")) : 0;
      if (offset === 16 && held === null)
        return new Promise(resolve => { held = resolve; });
      return paginatedEvidence(url);
    }
    return evidence();
  });
  h.byId("bucket").value = "10";
  await h.switchMode("now");
  const frozenCall = h.calls.filter(call => call.url.includes("range=rolling_300s")).at(-1);
  const frozenEnd = Number(new URL(frozenCall.url, "http://example.test").searchParams.get("end"));
  const pending = h.byId("history-download-json").listeners.click();
  await flush();
  assert.ok(held);
  await h.context.loadChart(null, frozenEnd + 10, 10, "", "", "rolling_300s");
  held(paginatedEvidence("/history/telemetry?range=rolling_300s&end=" + frozenEnd +
    "&bucket=10&bucket_offset=16"));
  await pending;
  await flush();
  const link = h.downloadLink();
  const file = JSON.parse(await h.blobs.get(link.href).text());
  assert.equal(file.mode, "now");
  assert.equal(file.live_state, "live");
  assert.equal(file.query.end, frozenEnd);
  assert.ok(h.calls.filter(call => call.url.includes("bucket_offset="))
    .every(call => call.url.includes("end=" + frozenEnd + "&")));
  h.context.leaveHistory();
});

test("Chart Data discards a conflicting bucket page instead of creating a partial file", async () => {
  const h = await harness(url => {
    if (url.includes("/telemetry/catalog")) return catalog();
    if (url.includes("bucket_offset=")) {
      const page = paginatedEvidence(url);
      page.coverage = coverage({ gaps: 999 });
      return page;
    }
    return paginatedEvidence(url);
  });
  await h.context.loadChart(0, 3000, 100);
  const link = await h.download("json");
  assert.equal(link.hidden, true);
  assert.equal(h.blobs.size, 0);
  assert.match(h.downloadStatus().textContent, /no file was created/);
});

test("Chart Data is not offered for a frozen query above the bounded page count", async () => {
  const h = await harness(url => {
    if (url.includes("/telemetry/catalog")) return catalog();
    return paginatedEvidence(url);
  });
  await h.context.loadChart(0, 5000, 1);
  assert.equal(h.byId("history-download-csv").disabled, true);
  assert.equal(h.byId("history-download-json").disabled, true);
  assert.match(h.downloadStatus().textContent, /bounded 256-page limit; no file was created/);
  const before = h.calls.length;
  await h.context.startTelemetryDownload("csv");
  assert.equal(h.calls.length, before);
  assert.equal(h.blobs.size, 0);
});

test("Chart Data keeps device/sensor identity and the sensor page capacity", async () => {
  const h = await harness(url => {
    if (url.includes("/telemetry/catalog")) return catalog();
    return paginatedEvidence(url);
  });
  await h.context.loadChart(0, 6500, 100, "VC-0001", "moisture");
  const link = await h.download("json");
  const file = JSON.parse(await h.blobs.get(link.href).text());
  assert.equal(file.query.device, "VC-0001");
  assert.equal(file.query.sensor, "moisture");
  assert.equal(file.page_capacity, 64);
  assert.equal(file.bucket_total, 65);
  assert.equal(file.page_count, 2);
  assert.ok(h.calls.filter(call => call.url.includes("bucket_offset="))
    .every(call => call.url.includes("device=VC-0001") && call.url.includes("sensor=moisture")));
});

test("Table mode refuses Chart Data and mode change, hiding and navigation revoke prepared files", async () => {
  const h = await harness(url => {
    if (url.includes("/telemetry/catalog")) return catalog();
    if (url.includes("/telemetry/current")) return currentValues();
    return paginatedEvidence(url);
  });
  await h.context.loadChart(0, 3000, 100);
  const first = await h.download("csv");
  const firstUrl = first.href;
  assert.equal(h.blobs.size, 1);
  await h.switchMode("table");
  assert.deepEqual(h.revoked, [firstUrl]);
  assert.equal(h.blobs.size, 0);
  assert.equal(h.byId("history-telemetry-download").hidden, true);
  assert.equal(h.byId("history-download-csv").disabled, true);
  await h.context.startTelemetryDownload("csv");
  assert.equal(h.blobs.size, 0);

  await h.switchMode("history");
  await h.context.loadChart(0, 3000, 100);
  const second = await h.download("json");
  const secondUrl = second.href;
  h.setHidden(true);
  assert.ok(h.revoked.includes(secondUrl));
  assert.equal(h.blobs.size, 0);
  assert.equal(h.downloadLink().hidden, true);
  h.setHidden(false);
  await flush();
  assert.equal(h.blobs.size, 0);

  const third = await h.download("csv");
  const thirdUrl = third.href;
  h.context.leaveHistory();
  assert.ok(h.revoked.includes(thirdUrl));
  assert.equal(h.blobs.size, 0);
});

test("Chart Data buttons stay disabled until a telemetry query succeeds", async () => {
  const h = await harness(() => ({ httpStatus: 503 }));
  assert.equal(h.byId("history-download-csv").disabled, true);
  assert.equal(h.byId("history-download-json").disabled, true);
  await h.context.startTelemetryDownload("csv");
  assert.equal(h.blobs.size, 0);
});

test("catalog calendar declarations enable Month/Year and make Day/Week prefer calendar tokens", async () => {
  const h = await harness(calendarHandler());
  const values = h.rangeSelect().children.map(option => option.value);
  assert.ok(values.includes("calendar_day"));
  assert.ok(values.includes("calendar_year"));
  assert.match(h.rangeSelect().children.find(option => option.value === "calendar_day").textContent,
    /calendar/);
  assert.equal(h.byId("history-scale-year").disabled, false);
  assert.equal(h.byId("history-scale-month").disabled, false);
  assert.equal(h.byId("history-scale-day")["aria-pressed"], "false");
  assert.equal(h.run("historyScaleToken"), null);
  assert.match(h.text(), /Calendar scales declared by the telemetry catalog use the controller clock/);

  h.byId("history-scale-week").listeners.click();
  await flush();
  assert.match(h.calls.at(-1).url, /range=calendar_week/);
  assert.doesNotMatch(h.calls.at(-1).url, /[?&]start=|[?&]end=/);
  assert.equal(h.rangeSelect().value, "calendar_week");
  assert.equal(h.byId("start").disabled, true);
  assert.equal(h.byId("end").disabled, true);

  h.byId("history-scale-month").listeners.click();
  await flush();
  assert.match(h.calls.at(-1).url, /range=calendar_month/);
  h.byId("history-scale-year").listeners.click();
  await flush();
  assert.match(h.calls.at(-1).url, /range=calendar_year/);
  assert.doesNotMatch(h.calls.at(-1).url, /[?&]start=|[?&]end=/);
  h.context.leaveHistory();
});

test("Day and Week fall back to rolling tokens only when calendar is undeclared", async () => {
  const h = await harness(rollingHandler());
  assert.equal(h.run("historyScaleToken"), null);
  assert.equal(h.byId("history-scale-day")["aria-pressed"], "false");
  assert.equal(h.byId("history-scale-week").disabled, false);
  h.byId("history-scale-week").listeners.click();
  await flush();
  assert.match(h.calls.at(-1).url, /range=rolling_604800s/);
  assert.equal(h.rangeSelect().value, "rolling_604800s");

  const undeclared = await harness(url => url.includes("/telemetry/catalog") ?
    catalog([
      { id: "rolling_3600s", kind: "rolling", seconds: 3600, supported: true },
      { id: "calendar_day", kind: "calendar", seconds: null, supported: false },
    ]) : evidence());
  assert.equal(undeclared.byId("history-scale-year").disabled, true);
  assert.equal(undeclared.byId("history-scale-month").disabled, true);
  assert.equal(undeclared.byId("history-scale-week").disabled, true);
  assert.equal(undeclared.byId("history-scale-day").disabled, true);
  assert.equal(undeclared.byId("history-scale-year").title,
    undeclared.context.t("history_scale_calendar_unavailable"));
  undeclared.context.leaveHistory();
  h.context.leaveHistory();
});

test("calendar evidence metadata is validated and inconsistent local/offset fields are rejected", async () => {
  const valid = await harness(calendarHandler());
  await valid.context.loadChart(null, null, 300, "", "", "calendar_day");
  assert.match(valid.text(), /Range anchor\ncontroller_local_fixed_offset/);
  assert.match(valid.text(), /Calendar range\ncalendar_day/);
  assert.match(valid.text(), /Local civil range \(fixed offset\)\n\[1000000, 1003600\)/);
  assert.match(valid.text(), /Calendar time basis\ncontroller_local_fixed_offset_not_utc/);
  valid.context.leaveHistory();

  const malformed = [
    { range: { local_start: 1000060 } },
    { range: { local_end: 1003660 } },
    { range: { utc_offset_min: 60 } },
    { range: { start: 1000000, end: 999999 } },
  ];
  for (const patch of malformed) {
    const h = await harness(url => url.includes("/telemetry/catalog") ?
      calendarCatalog() : calendarEvidence("calendar_day", patch));
    await h.context.loadChart(null, null, 300, "", "", "calendar_day");
    assert.match(h.text(), /Invalid or mismatched telemetry evidence/);
    assert.equal(h.canvas().hidden, true);
    assert.equal(h.all().some(node => node.tag === "table"), false);
    h.context.leaveHistory();
  }
  for (const field of ["kind", "range", "anchor", "time_basis", "utc_offset_min", "local_start", "local_end"]) {
    const h = await harness(url => url.includes("/telemetry/catalog") ?
      calendarCatalog() : calendarEvidence("calendar_day", { range: { [field]: undefined } }));
    await h.context.loadChart(null, null, 300, "", "", "calendar_day");
    assert.match(h.text(), /Invalid or mismatched telemetry evidence/);
    h.context.leaveHistory();
  }
});

test("clock_unavailable keeps the prior calendar chart and selection with a typed message", async () => {
  let failure = null;
  const h = await harness(url => {
    if (url.includes("/telemetry/catalog")) return calendarCatalog();
    if (failure) return failure;
    if (url.includes("range=calendar_")) {
      return calendarEvidence(new URL(url, "http://example.test").searchParams.get("range"));
    }
    return evidence();
  });
  h.byId("history-scale-day").listeners.click();
  await flush();
  const priorRows = h.all().find(node => node.tag === "tbody").children.length;
  const before = h.calls.length;
  failure = { httpStatus: 400, error: "clock_unavailable" };
  h.byId("history-scale-day").listeners.click();
  await flush();
  assert.match(h.text(), /clock_unavailable/);
  assert.match(h.text(), /controller clock is not valid/);
  assert.match(h.text(), /previous valid chart and bucket table remain displayed/);
  assert.equal(h.all().find(node => node.tag === "tbody").children.length, priorRows);
  assert.equal(h.canvas().hidden, false);
  assert.equal(h.calls.length, before + 1);
  assert.doesNotMatch(h.calls.at(-1).url, /[?&]start=|[?&]end=/);
  assert.equal(h.run("historyScaleToken"), "calendar_day");
  assert.equal(h.rangeSelect().value, "calendar_day");
  assert.equal(h.byId("history-scale-day")["aria-pressed"], "true");
  assert.equal(h.calls.some(call => /range=rolling_/.test(call.url) && call === h.calls.at(-1)), false);
  h.context.leaveHistory();
});

test("calendar Chart Data freezes the token with no start/end and records calendar metadata", async () => {
  const h = await harness(url => {
    if (url.includes("/telemetry/catalog")) return calendarCatalog();
    if (url.includes("range=calendar_day")) return calendarPage(url);
    return evidence();
  });
  await h.context.loadChart(null, null, 100, "", "", "calendar_day");
  const link = await h.download("json");
  const file = JSON.parse(await h.blobs.get(link.href).text());
  assert.equal(file.query.range_token, "calendar_day");
  assert.equal(file.query.start, 1000000);
  assert.equal(file.query.end, 1003600);
  assert.equal(file.range.kind, "calendar");
  assert.equal(file.range.range, "calendar_day");
  assert.equal(file.range.local_start, 1000000);
  assert.equal(file.range.local_end, 1003600);
  assert.equal(file.range.utc_offset_min, 0);
  assert.equal(file.range.time_basis, "controller_local_fixed_offset_not_utc");
  assert.equal(file.time_basis, "controller_local_fixed_offset_not_utc");
  assert.equal(file.page_count, 3);
  const calendarCalls = h.calls.filter(call => call.url.includes("range=calendar_day"));
  assert.ok(calendarCalls.length >= 3);
  for (const call of calendarCalls) {
    assert.doesNotMatch(call.url, /[?&]start=|[?&]end=/);
  }
  assert.ok(calendarCalls.some(call => call.url.includes("bucket_offset=16")));
  assert.ok(calendarCalls.some(call => call.url.includes("bucket_offset=32")));
  h.context.leaveHistory();
});

test("malformed calendar responses are rejected as invalid evidence, not empty history", async () => {
  const missingRange = calendarEvidence();
  delete missingRange.range;
  for (const response of [
    missingRange,
    calendarEvidence("calendar_day", { bucket_sec: 100 }),
    calendarEvidence("calendar_day", { buckets: [bucket(0)] }),
  ]) {
    const h = await harness(url => url.includes("/telemetry/catalog") ?
      calendarCatalog() : response);
    await h.context.loadChart(null, null, 300, "", "", "calendar_day");
    assert.match(h.text(), /Invalid or mismatched telemetry evidence/);
    assert.doesNotMatch(h.text(), /No measured samples/);
    assert.equal(h.canvas().hidden, true);
    h.context.leaveHistory();
  }
});

test("multi-series mode is an explicit control, disables Chart Data and leaves single mode intact", async () => {
  const h = await harness(multiHandler());
  assert.equal(h.byId("history-series-mode-group").role, "radiogroup");
  assert.equal(h.byId("history-series-mode-single")["aria-checked"], "true");
  assert.equal(h.byId("history-series-mode-multi")["aria-checked"], "false");
  assert.equal(h.byId("history-series-fields").hidden, true);
  assert.equal(h.byId("history-download-csv").disabled, false);

  await h.seriesMode("multi");
  assert.equal(h.byId("history-series-mode-multi")["aria-checked"], "true");
  assert.equal(h.byId("history-series-fields").hidden, false);
  assert.equal(h.byId("history-download-csv").disabled, true);
  assert.equal(h.byId("history-download-json").disabled, true);
  assert.match(h.downloadStatus().textContent, /not available for multi-series/);

  const before = h.calls.length;
  await h.context.startTelemetryDownload("csv");
  assert.equal(h.calls.length, before);
  assert.equal(h.blobs.size, 0);

  await h.seriesMode("single");
  assert.equal(h.byId("history-series-mode-single")["aria-checked"], "true");
  assert.equal(h.byId("history-series-fields").hidden, true);
  assert.doesNotMatch(h.calls.at(-1).url, /\/history\/telemetry\/series/);
  h.context.leaveHistory();
});

test("multi pair controls enforce 1..4 unique canonical pairs and build one exact shared query", async () => {
  const h = await harness(multiHandler());
  await h.seriesMode("multi");
  assert.equal(h.seriesRows().length, 1);
  await h.addSeries();
  await h.addSeries();
  await h.addSeries();
  assert.equal(h.seriesRows().length, 4);
  assert.equal(h.byId("history-series-add").disabled, true);
  await h.addSeries();
  assert.equal(h.seriesRows().length, 4);
  assert.match(h.text(), /at most 4/);

  await h.setPairs([["1", "3"], ["1", "4"], ["2", "5"], ["2", "6"]]);
  await h.selectRange("", { start: "1000", end: "1100", bucket: "10" });
  assert.match(h.calls.at(-1).url,
    /\/history\/telemetry\/series\?start=1000&end=1100&bucket=10&series=1:3,1:4,2:5,2:6$/);
  assert.match(h.status().textContent, /Multi-series telemetry query succeeded/);

  h.byId("history-scale-hour").listeners.click();
  await flush();
  const rolling = h.calls.at(-1).url;
  assert.match(rolling, /\/history\/telemetry\/series\?range=rolling_3600s&end=\d+&bucket=10&series=1:3,1:4,2:5,2:6$/);
  assert.doesNotMatch(rolling, /[?&]start=/);
  assert.match(h.text(), /Range anchor\nrolling_end/);

  while (h.seriesRows().length > 2) await h.removeSeries(h.seriesRows().length - 1);
  assert.equal(h.seriesRows().length, 2);
  await h.setPairs([["1", "3"], ["1", "3"]]);
  const beforeDuplicate = h.calls.length;
  await h.loadSeries();
  assert.equal(h.calls.length, beforeDuplicate);
  assert.match(h.text(), /series_duplicate/);
  assert.match(h.text(), /unique/);

  await h.setPairs([["01", "3"], ["1", "4"]]);
  const beforeInvalid = h.calls.length;
  await h.loadSeries();
  assert.equal(h.calls.length, beforeInvalid);
  assert.match(h.text(), /series_invalid/);

  await h.setPairs([["1", "3"], ["1", "4"]]);
  await h.removeSeries(1);
  assert.equal(h.seriesRows().length, 1);
  assert.equal(h.seriesRows()[0].fields.remove.disabled, true);
  h.context.leaveHistory();
});

test("multi lanes keep per-series units and no-sample buckets distinct from measured zero", async () => {
  const h = await harness(multiHandler({
    units: ["percent", "millidegree_celsius"],
    parameters: ["vc.moisture_pct", "vc.temp_mc"],
    gapIndex: 1, gapAt: 1,
    patch: (index, i) => index === 0 && i === 0 ? { quality: "mystery" } : null,
  }));
  await h.seriesMode("multi");
  await h.setPairs([["1", "3"], ["1", "4"]]);
  await h.selectRange("", { start: "0", end: "900", bucket: "300" });
  assert.equal(h.canvas().hidden, false);

  const labels = h.drawing.filter(([op]) => op === "fillText").map(part => String(part[1]));
  assert.ok(labels.some(value => value.includes("1:3") && value.includes("percent")));
  assert.ok(labels.some(value => value.includes("1:4") && value.includes("millidegree_celsius")));
  assert.ok(labels.some(value => value.startsWith("t=")));

  const tables = h.all().filter(node => node.tag === "table");
  assert.equal(tables.length, 2);
  assert.equal(tables[0]["data-series"], "1:3");
  assert.equal(tables[1]["data-series"], "1:4");
  const rows = table => table.children.find(child => child.tag === "tbody").children;
  assert.equal(rows(tables[0])[0].children[4].textContent, "unknown");
  assert.deepEqual(rows(tables[1])[1].children.slice(2, 8).map(cell => cell.textContent),
    ["0", "3", "gap only", "Unknown (no samples)", "Unknown (no samples)", "Unknown (no samples)"]);
  assert.equal(h.drawing.flat().some(value => typeof value === "number" && !Number.isFinite(value)), false);
  h.context.leaveHistory();
});

test("multi response rejects missing, extra, misaligned and mixed-range series without partial render", async () => {
  let bad = null;
  const h = await harness(multiHandler({ before: () => bad || undefined }));
  await h.seriesMode("multi");
  await h.setPairs([["1", "3"], ["1", "4"]]);
  await h.selectRange("", { start: "0", end: "600", bucket: "300" });
  const priorRows = h.all().filter(node => node.tag === "table").length;
  const good = multiEvidence([["1", "3"], ["1", "4"]], { start: 0, end: 600, bucket_sec: 300 });
  const extra = multiEvidence([["1", "3"], ["1", "4"]], { start: 0, end: 600, bucket_sec: 300 });
  extra.series.push({ ...extra.series[0], device: "2", sensor: "9" });
  const swapped = multiEvidence([["1", "4"], ["1", "3"]], { start: 0, end: 600, bucket_sec: 300 });
  const misaligned = multiEvidence([["1", "3"], ["1", "4"]], { start: 0, end: 600, bucket_sec: 300 });
  misaligned.series[1].buckets[1].t += 1;
  const mixedRange = multiEvidence([["1", "3"], ["1", "4"]], { start: 0, end: 600, bucket_sec: 300 });
  mixedRange.range.end += 100;
  for (const response of [
    { ...good, series: good.series.slice(0, 1) },
    extra,
    swapped,
    misaligned,
    mixedRange,
    { ...good, bucket_sec: 100 },
  ]) {
    bad = response;
    const before = h.calls.length;
    await h.loadSeries();
    assert.ok(h.calls.length > before);
    assert.match(h.status().textContent, /Invalid or mismatched multi-series telemetry evidence/);
    assert.match(h.status().textContent, /previous valid chart and bucket table remain displayed/);
    assert.equal(h.all().filter(node => node.tag === "table").length, priorRows);
    assert.equal(h.canvas().hidden, false);
  }
  bad = null;
  await h.loadSeries();
  assert.match(h.status().textContent, /Multi-series telemetry query succeeded/);
  h.context.leaveHistory();
});

test("multi continuation keeps the same pairs and appends aligned shared slots", async () => {
  const h = await harness(multiHandler());
  await h.seriesMode("multi");
  await h.setPairs([["1", "3"], ["1", "4"]]);
  await h.selectRange("", { start: "0", end: "3000", bucket: "100" });
  assert.equal(h.byId("history-series-more").hidden, false);
  const firstRows = h.all().find(node => node.tag === "table")
    .children.find(child => child.tag === "tbody").children.length;
  assert.equal(firstRows, 16);
  await h.loadSeriesMore();
  const continued = h.calls.at(-1).url;
  assert.match(continued, /start=0&end=3000&bucket=100&series=1:3,1:4&bucket_offset=16$/);
  const tables = h.all().filter(node => node.tag === "table");
  assert.equal(tables.length, 2);
  for (const table of tables)
    assert.equal(table.children.find(child => child.tag === "tbody").children.length, 30);
  assert.equal(h.byId("history-series-more").hidden, true);
  h.context.leaveHistory();
});

test("multi calendar scale shares controller metadata and sends no start or end", async () => {
  const h = await harness(multiHandler({ catalog: calendarCatalog }));
  await h.seriesMode("multi");
  await h.setPairs([["1", "3"]]);
  h.byId("history-scale-day").listeners.click();
  await flush();
  const call = h.calls.at(-1).url;
  assert.match(call, /\/history\/telemetry\/series\?range=calendar_day&bucket=/);
  assert.match(call, /series=1:3/);
  assert.doesNotMatch(call, /[?&]start=|[?&]end=/);
  assert.match(h.text(), /Range anchor\ncontroller_local_fixed_offset/);
  assert.match(h.text(), /Calendar range\ncalendar_day/);
  assert.match(h.text(), /Calendar time basis\ncontroller_local_fixed_offset_not_utc/);
  h.context.leaveHistory();
});

test("multi typed errors preserve the prior view and never fall back to single or another range", async () => {
  let failure = null;
  const h = await harness(multiHandler({ before: () => failure || undefined }));
  await h.seriesMode("multi");
  await h.setPairs([["1", "3"], ["1", "4"]]);
  await h.selectRange("", { start: "0", end: "600", bucket: "300" });
  const priorTables = h.all().filter(node => node.tag === "table").length;
  for (const [status, code] of [
    [400, "series_invalid"], [400, "series_duplicate"], [400, "series_too_many"],
    [400, "clock_unavailable"], [400, "range_conflict"],
    [503, "telemetry_source_unsupported"],
  ]) {
    failure = { httpStatus: status, error: code };
    const before = h.calls.length;
    await h.loadSeries();
    assert.equal(h.calls.length, before + 1);
    assert.match(h.calls.at(-1).url, /\/history\/telemetry\/series/);
    assert.match(h.status().textContent, new RegExp(code));
    assert.match(h.status().textContent, /previous valid chart and bucket table remain displayed/);
    assert.equal(h.all().filter(node => node.tag === "table").length, priorTables);
    assert.equal(h.canvas().hidden, false);
  }
  failure = null;
  await h.loadSeries();
  assert.match(h.status().textContent, /Multi-series telemetry query succeeded/);
  h.context.leaveHistory();
});

test("failed mode and series transitions clear prior zoomed evidence and cancel gestures", async () => {
  let failSingle = false, failMulti = false, release;
  const normal = multiHandler({ before: () => failMulti ? { httpStatus: 400, error: "range_conflict" } : undefined,
    fallback: () => failSingle ? { httpStatus: 400, error: "range_conflict" } :
      evidence({ buckets: Array.from({ length: 12 }, (_, i) => bucket(i * 300)) }) });
  const h = await harness(url => url.includes("start=300") ? new Promise(resolve => { release = resolve; }) : normal(url));
  h.byId("history-zoom-in").listeners.click();
  h.canvas().listeners.pointerdown({ pointerId: 7, pointerType: "touch", clientX: 400 });
  const pending = h.context.loadChart(300, 3600, 300);
  await flush();
  failMulti = true;
  await h.seriesMode("multi");
  await h.setPairs([["1", "3"]]);
  await h.loadSeries();
  assert.match(h.status().textContent, /No previous valid chart or bucket table/);
  assert.equal(h.run("historyViewState"), null);
  assert.equal(h.canvas().hidden, true);
  assert.equal(h.all().filter(n => n.tag === "table").length, 0);
  release(evidence({ range: range(300, 3600), buckets: [bucket(300)] }));
  await pending;
  assert.equal(h.run("historyViewState"), null);

  failMulti = false;
  await h.loadSeries();
  h.byId("history-zoom-in").listeners.click();
  assert.equal(h.run("historyViewState.kind"), "multi");
  failSingle = true;
  await h.seriesMode("single");
  await h.context.loadChart();
  assert.match(h.status().textContent, /No previous valid chart or bucket table/);
  assert.equal(h.run("historyViewState"), null);
  assert.equal(h.byId("history-reset").disabled, true);
  assert.equal(h.all().filter(n => n.tag === "table").length, 0);
  h.canvas().listeners.pointermove({ pointerId: 7, buttons: 1, clientX: 100 });
  assert.equal(h.run("historyViewState"), null);
  h.context.leaveHistory();
});

test("failed History to Now transition does not retain a stale chart", async () => {
  let fail = false;
  const h = await harness(url => url.includes("/telemetry/catalog") ? catalog() :
    fail ? { httpStatus: 400, error: "range_conflict" } :
      evidence({ buckets: Array.from({ length: 12 }, (_, i) => bucket(i * 300)) }));
  h.byId("history-zoom-in").listeners.click();
  fail = true;
  await h.switchMode("now");
  assert.match(h.status().textContent, /No previous valid chart or bucket table/);
  assert.equal(h.run("historyViewState"), null);
  assert.equal(h.canvas().hidden, true);
  assert.equal(h.all().filter(n => n.tag === "table").length, 0);
  h.context.leaveHistory();
});

test("overlapping single and multi failures restore committed canvas visibility", async () => {
  let release, delayed = false, fail = false;
  const normal = multiHandler({ before: () => delayed ? new Promise(resolve => { release = resolve; }) :
    fail ? { httpStatus: 400, error: "range_conflict" } : undefined,
    fallback: () => delayed ? new Promise(resolve => { release = resolve; }) :
      fail ? { httpStatus: 400, error: "range_conflict" } : evidence() });
  const h = await harness(normal);
  for (const kind of ["single", "multi"]) {
    if (kind === "multi") {
      await h.seriesMode("multi"); await h.setPairs([["1", "3"]]); await h.loadSeries();
    }
    delayed = true;
    const first = kind === "single" ? h.context.loadChart() :
      h.context.loadMultiChart(0, 3600, 300, [{ device: "1", sensor: "3" }], "");
    await flush();
    assert.equal(h.canvas().hidden, true);
    delayed = false; fail = true;
    const second = kind === "single" ? h.context.loadChart() :
      h.context.loadMultiChart(0, 3600, 300, [{ device: "1", sensor: "3" }], "");
    await second;
    assert.equal(h.canvas().hidden, false);
    assert.match(h.status().textContent, /previous valid chart and bucket table remain displayed/);
    release({ httpStatus: 400, error: "range_conflict" });
    await first;
    assert.equal(h.canvas().hidden, false);
    fail = false;
  }
  h.context.leaveHistory();
});

test("pausing Now cancels a delayed refresh without replacing the inspected window", async () => {
  let delay = false, release;
  const normal = rollingHandler();
  const h = await harness(url => delay && url.includes("range=rolling_300s") ?
    new Promise(resolve => { release = resolve; }) : normal(url));
  h.byId("bucket").value = "50";
  await h.switchMode("now");
  h.run("historyZoomView(0.5)");
  const before = h.byId("history-view-status").textContent;
  delay = true;
  const pending = h.context.refreshHistoryNow();
  await flush();
  const call = h.calls.at(-1);
  h.canvas().listeners.keydown({ key: "ArrowLeft", preventDefault() {} });
  assert.equal(call.options.signal.aborted, true);
  assert.equal(h.canvas().hidden, false);
  const inspected = h.byId("history-view-status").textContent;
  assert.notEqual(inspected, before);
  const end = Number(new URL(call.url, "http://example.test").searchParams.get("end"));
  release(evidence({ bucket_sec: 50, range: range(end - 300, end, "rolling_end"),
    buckets: Array.from({ length: 6 }, (_, i) => bucket(end - 300 + i * 50)) }));
  await pending;
  assert.equal(h.byId("history-view-status").textContent, inspected);
  assert.equal(h.byId("history-now-live").textContent, "PAUSED");
  h.context.leaveHistory();
});

test("Now uses single mode and restores History multi draft on return", async () => {
  const rolling = rollingHandler();
  const h = await harness(multiHandler({ fallback: rolling }));
  await h.seriesMode("multi"); await h.setPairs([["1", "3"]]);
  h.byId("bucket").value = "50";
  await h.switchMode("now");
  assert.equal(h.run("historySeriesMode"), "single");
  assert.equal(h.run("historyChartFields.device.hidden"), false);
  assert.equal(h.byId("history-download-csv").disabled, false);
  assert.match(h.calls.at(-1).url, /\/history\/telemetry\?/);
  await h.switchMode("history");
  assert.equal(h.run("historySeriesMode"), "multi");
  assert.equal(h.seriesRows()[0].fields.device.input.value, "1");
  assert.equal(h.seriesRows()[0].fields.sensor.input.value, "3");
  await h.loadSeries();
  assert.match(h.calls.at(-1).url, /\/history\/telemetry\/series\?/);
  h.context.leaveHistory();
});

test("failed single and multi scale requests restore the committed scale", async () => {
  let fail = false;
  const rolling = rollingHandler();
  const h = await harness(multiHandler({ before: () => fail ? { httpStatus: 400, error: "range_conflict" } : undefined,
    fallback: url => fail ? { httpStatus: 400, error: "range_conflict" } : rolling(url) }));
  for (const kind of ["single", "multi"]) {
    if (kind === "multi") { await h.seriesMode("multi"); await h.setPairs([["1", "3"]]); }
    fail = false;
    await h.context.selectHistoryScale(h.run("HISTORY_SCALES.find(s => s.key === 'hour')"));
    assert.equal(h.byId("history-scale-hour")["aria-pressed"], "true");
    fail = true;
    await h.context.selectHistoryScale(h.run("HISTORY_SCALES.find(s => s.key === 'day')"));
    assert.equal(h.byId("history-scale-hour")["aria-pressed"], "true");
    assert.equal(h.byId("history-scale-day")["aria-pressed"], "false");
    assert.match(h.status().textContent, /previous valid chart and bucket table remain displayed/);
  }
  h.context.leaveHistory();
});

test("Now view buttons pause scheduled or pending refresh without requests", async () => {
  for (const pending of [false, true]) for (const id of ["history-zoom-in", "history-zoom-out",
    "history-pan-left", "history-pan-right", "history-reset"]) {
    let delay = false, release;
    const normal = rollingHandler();
    const h = await harness(url => delay && url.includes("range=rolling_300s") ?
      new Promise(resolve => { release = resolve; }) : normal(url));
    h.byId("bucket").value = "50";
    await h.switchMode("now");
    if (id !== "history-zoom-in") h.run("historyZoomView(0.5)");
    if (id === "history-pan-right") h.run("historyPanView(-1)");
    let running;
    if (pending) {
      delay = true;
      running = h.context.refreshHistoryNow();
      await flush();
    }
    const calls = h.calls.length, call = h.calls.at(-1);
    h.byId(id).listeners.click();
    assert.equal(h.byId("history-now-live").textContent, "PAUSED", id);
    assert.equal(h.run("historyNowTimer === null"), true);
    assert.equal(h.calls.length, calls);
    const window = h.byId("history-view-status").textContent;
    if (pending) {
      assert.equal(call.options.signal.aborted, true);
      release(normal(call.url));
      await running;
      assert.equal(h.byId("history-view-status").textContent, window);
    }
    h.context.leaveHistory();
  }
});

test("superseding failed form requests keep committed scale and a labeled draft", async () => {
  for (const kind of ["single", "multi"]) {
    let delayed = false, fail = false, release;
    const rolling = rollingHandler();
    const respond = url => delayed && url.includes("range=rolling_86400s") ?
      new Promise(resolve => { release = resolve; }) : fail ? { httpStatus: 400, error: "range_conflict" } : undefined;
    const h = await harness(multiHandler({ before: respond, fallback: url => respond(url) || rolling(url) }));
    if (kind === "multi") { await h.seriesMode("multi"); await h.setPairs([["1", "3"]]); }
    await h.context.selectHistoryScale(h.run("HISTORY_SCALES.find(s => s.key === 'hour')"));
    delayed = true;
    const old = h.context.selectHistoryScale(h.run("HISTORY_SCALES.find(s => s.key === 'day')"));
    await flush();
    assert.equal(h.byId("history-scale-hour")["aria-pressed"], "true");
    assert.equal(h.rangeSelect().value, "rolling_86400s");
    fail = true;
    await h.selectRange("", { start: "0", end: "600", bucket: "300" });
    assert.equal(h.byId("history-scale-hour")["aria-pressed"], "true");
    assert.equal(h.rangeSelect().value, "");
    assert.match(h.text(), /Query fields are a draft and may not match the displayed chart/);
    fail = false;
    await h.selectRange("", { start: "0", end: "600", bucket: "300" });
    assert.equal(h.byId("history-scale-hour")["aria-pressed"], "false");
    assert.match(h.calls.at(-1).url, /start=0&end=600/);
    release({ httpStatus: 400, error: "range_conflict" });
    await old;
    assert.equal(h.byId("history-scale-hour")["aria-pressed"], "false");
    assert.equal(h.run("historyCommittedScale"), null);
    h.context.leaveHistory();
  }
});

test("returning to a custom History query requires explicit load without guessed defaults", async () => {
  for (const kind of ["single", "multi"]) for (const mode of ["now", "table"]) {
    const rolling = rollingHandler(url => {
      const q = new URL(url, "http://example.test").searchParams;
      const start = Number(q.get("start")), end = Number(q.get("end")), width = Number(q.get("bucket"));
      return evidence({ range: range(start, end), bucket_sec: width,
        buckets: Array.from({ length: Math.min(2, Math.ceil((end - start) / width)) }, (_, i) => bucket(start + i * width)) });
    });
    const h = await harness(multiHandler({ fallback: rolling }));
    if (kind === "multi") { await h.seriesMode("multi"); await h.setPairs([["7", "9"]]); }
    await h.selectRange("", { start: "1200", end: "2400", bucket: "200" });
    assert.match(h.status().textContent, /query succeeded/);
    await h.switchMode(mode);
    const count = h.calls.length;
    await h.switchMode("history");
    assert.equal(h.calls.length, count);
    assert.match(h.status().textContent, /No History chart is loaded/);
    assert.equal(h.canvas().hidden, true);
    assert.equal(h.rangeSelect().value, "");
    assert.equal(h.byId("start").value, "1200");
    assert.equal(h.byId("end").value, "2400");
    assert.equal(h.byId("bucket").value, "200");
    if (kind === "multi") {
      assert.equal(h.seriesRows()[0].fields.device.input.value, "7");
      assert.equal(h.seriesRows()[0].fields.sensor.input.value, "9");
    }
    await h.selectRange("", { start: "1200", end: "2400", bucket: "200" });
    assert.match(h.calls.at(-1).url, /start=1200&end=2400&bucket=200/);
    if (kind === "multi") assert.match(h.calls.at(-1).url, /series=7:9/);
    h.context.leaveHistory();
  }
});

test("rolling and preferred calendar variants do not mislabel applied scale", async () => {
  for (const kind of ["single", "multi"]) {
    const h = await harness(multiHandler({ catalog: calendarCatalog, fallback: calendarHandler(rollingHandler()) }));
    if (kind === "multi") { await h.seriesMode("multi"); await h.setPairs([["1", "3"]]); }
    for (const [rolling, calendar, key] of [["rolling_86400s", "calendar_day", "day"],
      ["rolling_604800s", "calendar_week", "week"]]) {
      const load = token => kind === "single" ? h.context.loadChart(null, 1000000, 300, "", "", token) :
        h.context.loadMultiChart(null, 1000000, 300, [{ device: "1", sensor: "3" }], token);
      await load(rolling);
      assert.match(h.status().textContent, /query succeeded/);
      assert.equal(h.byId("history-scale-" + key)["aria-pressed"], "false");
      assert.match(h.text(), /some ranges have no matching button/);
      await load(calendar);
      assert.match(h.status().textContent, /query succeeded/);
      assert.equal(h.byId("history-scale-" + key)["aria-pressed"], "true");
    }
    h.context.leaveHistory();
  }
});

test("delayed catalog cannot replace early single or multi custom queries", async () => {
  for (const kind of ["single", "multi"]) for (const failed of [false, true]) {
    let delay = false, release;
    const handler = multiHandler({ fallback: url => url.includes("/config/owner") ? { available: false } :
      url.includes("/history/telemetry?") ? paginatedEvidence(url) : undefined });
    const h = await harness(url => url.includes("/telemetry/catalog") && delay ?
      new Promise(resolve => { release = resolve; }) : handler(url));
    h.context.document.getElementById = () => h.context.root;
    h.context.renderLogList = () => {};
    delay = true;
    const loading = h.context.loadHistory();
    await flush();
    assert.ok(release);
    if (kind === "multi") { await h.seriesMode("multi"); await h.setPairs([["7", "9"]]); }
    await h.selectRange("", { start: "1200", end: "2400", bucket: "200" });
    assert.match(h.status().textContent, /query succeeded/);
    const state = h.byId("history-view-status").textContent;
    const calls = h.calls.filter(call => call.url.includes("/history/telemetry")).length;
    release(failed ? { httpStatus: 503 } : catalog());
    await loading;
    assert.equal(h.calls.filter(call => call.url.includes("/history/telemetry")).length, calls);
    assert.equal(h.byId("history-view-status").textContent, state);
    assert.match(h.status().textContent, /query succeeded/);
    assert.equal(h.run("historyCommittedScale"), null);
    assert.equal(h.run("historyScaleToken"), null);
    h.context.leaveHistory();
  }
});

test("untouched catalog initializes once; edits and late navigation fence initialization", async () => {
  for (const action of ["none", "edit", "leave"]) {
    let delay = false, release;
    const handler = multiHandler({ fallback: url => url.includes("/config/owner") ? { available: false } :
      url.includes("/history/telemetry?") ? paginatedEvidence(url) : undefined });
    const h = await harness(url => url.includes("/telemetry/catalog") && delay ?
      new Promise(resolve => { release = resolve; }) : handler(url));
    h.context.document.getElementById = () => h.context.root;
    h.context.renderLogList = () => {};
    delay = true;
    const loading = h.context.loadHistory();
    await flush();
    if (action === "edit") { h.byId("start").value = "1234"; h.context.root.listeners.input({}); }
    if (action === "leave") h.context.leaveHistory();
    const count = h.calls.filter(call => call.url.includes("/history/telemetry")).length;
    release(catalog());
    await loading;
    assert.equal(h.calls.filter(call => call.url.includes("/history/telemetry")).length,
      count + (action === "none" ? 1 : 0));
    if (action === "edit") assert.equal(h.byId("start").value, "1234");
    h.context.leaveHistory();
  }
});

test("pre-catalog drafts survive Now and Table returns without a committed scale", async () => {
  for (const kind of ["single", "multi"]) for (const mode of ["now", "table"]) {
    let delay = false, release;
    const handler = multiHandler({ fallback: url => url.includes("/config/owner") ? { available: false } :
      url.includes("/history/telemetry?") ? paginatedEvidence(url) : undefined });
    const h = await harness(url => url.includes("/telemetry/catalog") && delay ?
      new Promise(resolve => { release = resolve; }) : handler(url));
    h.context.document.getElementById = () => h.context.root;
    h.context.renderLogList = () => {};
    h.run("historyScaleToken = 'rolling_3600s'");
    delay = true;
    const loading = h.context.loadHistory();
    await flush();
    if (kind === "multi") { await h.seriesMode("multi"); await h.setPairs([["7", "9"]]); }
    h.byId("start").value = "1234";
    h.byId("end").value = "2345";
    h.byId("bucket").value = "100";
    h.context.root.listeners.input({});
    release(catalog());
    await loading;
    assert.equal(h.run("historyCommittedScale"), null);
    await h.switchMode(mode);
    const before = h.calls.length;
    await h.switchMode("history");
    assert.equal(h.calls.length, before);
    assert.match(h.status().textContent, /No History chart is loaded/);
    assert.equal(h.byId("start").value, "1234");
    assert.equal(h.byId("end").value, "2345");
    assert.equal(h.byId("bucket").value, "100");
    assert.equal(h.rangeSelect().value, "");
    if (kind === "multi") {
      assert.equal(h.seriesRows()[0].fields.device.input.value, "7");
      assert.equal(h.seriesRows()[0].fields.sensor.input.value, "9");
    }
    h.context.leaveHistory();
  }
});

test("committed scale transitions preserve later drafts without mixed automatic queries", async () => {
  for (const kind of ["single", "multi"]) for (const target of ["now", "table", "series"]) {
    const h = await harness(multiHandler({ fallback: rollingHandler() }));
    if (kind === "multi") { await h.seriesMode("multi"); await h.setPairs([["7", "9"]]); }
    await h.context.selectHistoryScale(h.run("HISTORY_SCALES.find(s => s.key === 'hour')"));
    assert.equal(h.run("historyCommittedScale"), "rolling_3600s");
    h.rangeSelect().value = "";
    h.byId("start").value = "1234";
    h.byId("end").value = "2345";
    h.byId("bucket").value = "100";
    h.byId("device").value = "draft-device";
    h.byId("sensor").value = "draft-sensor";
    if (target === "series") {
      const before = h.calls.length;
      await h.seriesMode(kind === "single" ? "multi" : "single");
      assert.equal(h.calls.length, before);
    } else {
      await h.switchMode(target);
      const before = h.calls.length;
      await h.switchMode("history");
      assert.equal(h.calls.length, before);
    }
    assert.match(h.status().textContent, /No History chart is loaded/);
    assert.equal(h.rangeSelect().value, "");
    assert.equal(h.byId("start").value, "1234");
    assert.equal(h.byId("end").value, "2345");
    assert.equal(h.byId("bucket").value, "100");
    assert.equal(h.byId("device").value, "draft-device");
    assert.equal(h.byId("sensor").value, "draft-sensor");
    if (kind === "multi") assert.equal(h.seriesRows()[0].fields.device.input.value, "7");
    h.context.leaveHistory();
  }
});

test("reopened shell rejects stale catalog capabilities and late responses", async () => {
  const releases = [];
  const h = await harness();
  assert.equal(h.run("historyScaleForToken(null)"), null);
  assert.equal(h.run("historyScaleForToken('')"), null);
  h.context.fetch = async url => {
    if (url.includes("/telemetry/catalog")) return new Promise(resolve => {
      releases.push(data => resolve({ ok: true, status: 200, json: async () => data }));
    });
    return { ok: true, status: 200, json: async () => evidence() };
  };
  const old = h.context.loadTelemetryCatalog();
  h.context.leaveHistory();
  h.context.renderHistoryShell(h.context.root);
  const fresh = h.context.loadTelemetryCatalog();
  assert.equal(h.byId("history-scale-day").disabled, true);
  assert.equal(h.run("historyCalendarRanges.size"), 0);
  h.byId("history-scale-day").listeners.click();
  h.byId("start").value = "1234";
  h.context.root.listeners.input({});
  releases[0](calendarCatalog());
  await old;
  assert.equal(h.byId("history-scale-day").disabled, true);
  assert.equal(h.run("historyCalendarRanges.size"), 0);
  releases[1](catalog([{ id: "rolling_3600s", kind: "rolling", seconds: 3600, supported: true }]));
  await fresh;
  assert.equal(h.byId("history-scale-day").disabled, true);
  assert.equal(h.byId("history-scale-hour").disabled, false);
  assert.equal(h.byId("start").value, "1234");
  assert.equal(h.rangeSelect().value, "");
  h.context.leaveHistory();
});

test("failed early single and multi queries are not replaced by catalog initialization", async () => {
  for (const kind of ["single", "multi"]) {
    let delay = false, release;
    const handler = multiHandler({ before: () => delay ? { httpStatus: 400, error: "range_conflict" } : undefined,
      fallback: url => url.includes("/config/owner") ? { available: false } :
        url.includes("/history/telemetry?") && delay ? { httpStatus: 400, error: "range_conflict" } : evidence() });
    const h = await harness(url => url.includes("/telemetry/catalog") && delay ?
      new Promise(resolve => { release = resolve; }) : handler(url));
    h.context.document.getElementById = () => h.context.root;
    h.context.renderLogList = () => {};
    delay = true;
    const loading = h.context.loadHistory();
    await flush();
    if (kind === "multi") { await h.seriesMode("multi"); await h.setPairs([["7", "9"]]); }
    await h.selectRange("", { start: "1200", end: "2400", bucket: "200" });
    assert.match(h.status().textContent, /range_conflict/);
    const count = h.calls.filter(call => call.url.includes("/history/telemetry")).length;
    release(catalog());
    await loading;
    assert.equal(h.calls.filter(call => call.url.includes("/history/telemetry")).length, count);
    assert.match(h.status().textContent, /range_conflict/);
    h.context.leaveHistory();
  }
});

test("mode transition clears stale multi-series success status", async () => {
  const h = await harness(multiHandler({ fallback: rollingHandler() }));
  await h.seriesMode("multi"); await h.setPairs([["1", "3"]]); await h.loadSeries();
  assert.match(h.byId("history-series-status").textContent, /query succeeded/);
  await h.switchMode("now");
  assert.equal(h.byId("history-series-status").textContent, "");
  await h.switchMode("history");
  assert.doesNotMatch(h.byId("history-series-status").textContent, /query succeeded/);
  h.context.leaveHistory();
});

test("teardown ignores late multi-series responses", async () => {
  let release = null;
  const h = await harness(multiHandler({
    before: () => new Promise(resolve => { release = resolve; }),
  }));
  await h.seriesMode("multi");
  await h.setPairs([["1", "3"]]);
  const priorTables = h.all().filter(node => node.tag === "table").length;
  const pending = h.context.loadMultiChart(0, 600, 300,
    [{ device: "1", sensor: "3" }], "");
  await flush();
  const signal = h.calls.at(-1).options.signal;
  assert.equal(signal.aborted, false);
  h.context.leaveHistory();
  assert.equal(signal.aborted, true);
  release(multiEvidence([["1", "3"]], { start: 0, end: 600, bucket_sec: 300 }));
  await pending;
  assert.match(h.text(), /Loading multi-series telemetry buckets/);
  assert.equal(h.run("historyMultiValid"), false);
  assert.equal(h.all().filter(node => node.tag === "table").length, priorTables);
});

test("zoom, pan, keyboard and reset change only the bounded view window", async () => {
  const buckets = Array.from({ length: 12 }, (_, i) => bucket(i * 300, { mean: i, min: i - 1, max: i + 1 }));
  const data = evidence({ buckets });
  const h = await harness(() => data);
  const snapshot = JSON.stringify(data);
  const calls = h.calls.length;
  const checkRows = () => {
    const start = h.run("historyViewState.start"), end = h.run("historyViewState.end");
    const rows = h.all().find(n => n.tag === "tbody").children;
    assert.deepEqual(rows.map(row => Number(row.children[0].textContent)),
      buckets.slice(start, end + 1).map(b => b.t));
  };
  checkRows();
  assert.equal(h.run("historyViewState.start"), 0);
  assert.equal(h.run("historyViewState.end"), 11);
  assert.equal(h.byId("history-reset").disabled, true);

  h.byId("history-zoom-in").listeners.click();
  await flush();
  assert.equal(h.run("historyViewState.end - historyViewState.start + 1"), 6);
  checkRows();
  assert.equal(h.byId("history-reset").disabled, false);
  h.byId("history-pan-right").listeners.click();
  await flush();
  assert.ok(h.run("historyViewState.start") > 0);
  checkRows();
  h.canvas().listeners.keydown({ key: "+", preventDefault() {} });
  await flush();
  assert.equal(h.run("historyViewState.end - historyViewState.start + 1"), 3);
  checkRows();
  h.canvas().listeners.keydown({ key: "ArrowLeft", preventDefault() {} });
  await flush();
  h.canvas().listeners.keydown({ key: "-", preventDefault() {} });
  await flush();
  assert.equal(h.run("historyViewState.end - historyViewState.start + 1"), 6);
  h.canvas().listeners.keydown({ key: "ArrowRight", preventDefault() {} });
  await flush();
  for (let i = 0; i < 20; i++) h.byId("history-pan-right").listeners.click();
  assert.ok(h.run("historyViewState.end") <= 11);
  for (let i = 0; i < 20; i++) h.byId("history-pan-left").listeners.click();
  assert.ok(h.run("historyViewState.start") >= 0);
  for (let i = 0; i < 20; i++) h.byId("history-zoom-out").listeners.click();
  assert.equal(h.run("historyViewState.start"), 0);
  assert.equal(h.run("historyViewState.end"), 11);

  h.byId("history-zoom-in").listeners.click();
  h.byId("history-reset").listeners.click();
  await flush();
  assert.equal(h.run("historyViewState.start"), 0);
  assert.equal(h.run("historyViewState.end"), 11);
  assert.equal(h.byId("history-reset").disabled, true);
  checkRows();
  assert.equal(h.calls.length, calls);
  assert.equal(JSON.stringify(data), snapshot);
  h.context.leaveHistory();
});

test("cursor readout shows bucket time and value, keeps no-sample unknown and clears on leave", async () => {
  const data = evidence({ buckets: [bucket(0), bucket(300, { count: 0, gaps: 2, min: 0, max: 0, mean: 0, quality: "gap_only" }),
    bucket(600), bucket(900)] });
  const h = await harness(() => data);
  const cursor = h.byId("history-chart-cursor");
  assert.equal(cursor.hidden, true);

  h.canvas().listeners.pointermove({ clientX: 30 });
  await flush();
  assert.equal(cursor.hidden, false);
  assert.match(cursor.textContent, /Bucket time: t=0/);
  assert.match(cursor.textContent, /Value: 2/);

  h.canvas().listeners.pointermove({ clientX: 223 });
  await flush();
  assert.match(cursor.textContent, /t=300/);
  assert.match(cursor.textContent, /Unknown \(no samples\)/);
  assert.doesNotMatch(cursor.textContent, /Value: 0/);

  h.canvas().listeners.pointermove({ clientX: 610 });
  await flush();
  assert.match(cursor.textContent, /t=900/);

  let draws = h.drawing.filter(([op]) => op === "clearRect").length;
  h.canvas().listeners.pointercancel({});
  assert.equal(cursor.hidden, true);
  assert.equal(h.drawing.filter(([op]) => op === "clearRect").length, draws + 1);
  h.canvas().listeners.pointermove({ clientX: 30 });
  draws = h.drawing.filter(([op]) => op === "clearRect").length;
  h.canvas().getBoundingClientRect = () => ({ left: 0, width: 0, height: 220 });
  h.canvas().listeners.pointermove({ clientX: 100 });
  assert.equal(cursor.hidden, true);
  assert.equal(h.drawing.filter(([op]) => op === "clearRect").length, draws + 1);
  assert.equal(h.run("historyPointerOffsetX({ clientX: 100 })"), null);

  h.canvas().getBoundingClientRect = () => ({ left: 0, width: 640, height: 220 });
  h.canvas().listeners.pointermove({ clientX: 30 });
  draws = h.drawing.filter(([op]) => op === "clearRect").length;
  h.canvas().listeners.pointerleave();
  await flush();
  assert.equal(cursor.hidden, true);
  assert.equal(cursor.textContent, "");
  assert.equal(h.drawing.filter(([op]) => op === "clearRect").length, draws + 1);
  h.context.leaveHistory();
});

test("new query commits and pointer cancellation terminate old gestures", async () => {
  let release;
  const data = evidence({ buckets: Array.from({ length: 12 }, (_, i) => bucket(i * 300)) });
  const h = await harness(url => url.includes("start=300") ? new Promise(resolve => { release = resolve; }) :
    url.includes("/telemetry/catalog") ? catalog() : data);
  h.byId("history-zoom-in").listeners.click();
  const pending = h.context.loadChart(300, 3600, 300);
  await Promise.resolve();
  assert.equal(h.all().find(n => n.tag === "tbody").children.length, 6);
  h.canvas().listeners.pointerdown({ pointerId: 1, pointerType: "touch", clientX: 400 });
  release(evidence({ range: range(300, 3600), buckets: Array.from({ length: 11 }, (_, i) => bucket(300 + i * 300)) }));
  await pending;
  const calls = h.calls.length;
  h.canvas().listeners.pointermove({ pointerId: 1, buttons: 1, clientX: 100 });
  assert.equal(h.run("historyViewState.start"), 0);
  assert.equal(h.run("historyViewState.end"), 10);
  assert.equal(h.all().find(n => n.tag === "tbody").children.length, 11);
  assert.equal(h.all().find(n => n.tag === "tbody").children[0].children[0].textContent, "300");
  assert.equal(h.byId("history-chart-cursor").hidden, true);
  h.canvas().listeners.pointerup({ pointerId: 1 });
  h.byId("history-zoom-in").listeners.click();
  h.canvas().listeners.pointerdown({ pointerId: 1, pointerType: "touch", clientX: 100 });
  h.canvas().listeners.pointerdown({ pointerId: 2, pointerType: "touch", clientX: 500 });
  h.canvas().listeners.pointercancel({ pointerId: 1 });
  const view = h.byId("history-view-status").textContent;
  h.canvas().listeners.pointermove({ pointerId: 2, buttons: 1, clientX: 200 });
  assert.equal(h.byId("history-view-status").textContent, view);
  assert.equal(h.byId("history-chart-cursor").hidden, true);
  h.canvas().listeners.pointerup({ pointerId: 2 });
  h.canvas().listeners.pointermove({ pointerId: 2, buttons: 0, clientX: 200 });
  assert.equal(h.byId("history-chart-cursor").hidden, false);
  assert.equal(h.calls.length, calls);
  h.context.leaveHistory();
});

test("retired pointers cannot cancel newer gestures or poison replacement shells", async () => {
  const data = evidence({ buckets: Array.from({ length: 12 }, (_, i) => bucket(i * 300)) });
  const h = await harness(url => url.includes("/telemetry/catalog") ? catalog() : data);
  const old = h.canvas();
  h.byId("history-zoom-in").listeners.click();
  old.listeners.pointerdown({ pointerId: 10, pointerType: "touch", clientX: 400 });
  h.run("historySetView('single', historyViewState.buckets, 300, null)");
  h.byId("history-zoom-in").listeners.click();
  old.listeners.pointerdown({ pointerId: 11, pointerType: "pen", clientX: 500 });
  old.listeners.pointerleave({ pointerId: 10 });
  old.listeners.pointerleave({ pointerId: 99 });
  old.listeners.pointerup({ pointerId: 10 });
  old.listeners.pointercancel({ pointerId: 99 });
  old.listeners.pointermove({ pointerId: 11, buttons: 1, clientX: 100 });
  assert.ok(h.run("historyViewState.start") > 3);
  old.listeners.pointerup({ pointerId: 11 });

  old.listeners.pointerdown({ pointerId: 10, pointerType: "touch", clientX: 400 });
  await h.switchMode("table");
  await h.switchMode("history");
  await h.context.loadChart();
  await flush();
  h.byId("history-zoom-in").listeners.click();
  old.listeners.pointerdown({ pointerId: 10, pointerType: "touch", clientX: 500 });
  old.listeners.pointermove({ pointerId: 10, buttons: 1, clientX: 100 });
  assert.ok(h.run("historyViewState.start") > 3);
  h.context.leaveHistory();
  h.context.renderHistoryShell(h.context.root);
  await h.context.loadChart();
  const current = h.canvas();
  assert.notEqual(current, old);
  h.byId("history-zoom-in").listeners.click();
  current.listeners.pointerdown({ pointerId: 10, pointerType: "touch", clientX: 500 });
  old.listeners.pointerup({ pointerId: 10 });
  old.listeners.pointercancel({ pointerId: 10 });
  const before = h.byId("history-view-status").textContent;
  old.listeners.wheel({ deltaY: 1, preventDefault() { throw new Error("stale wheel handled"); } });
  old.listeners.keydown({ key: "Home", preventDefault() { throw new Error("stale key handled"); } });
  assert.equal(h.byId("history-view-status").textContent, before);
  current.listeners.pointermove({ pointerId: 10, buttons: 1, clientX: 100 });
  assert.ok(h.run("historyViewState.start") > 3);
  h.context.leaveHistory();
});

test("releasing either pinch pointer suppresses the other until release", async () => {
  const data = evidence({ buckets: Array.from({ length: 12 }, (_, i) => bucket(i * 300)) });
  const h = await harness(url => url.includes("/telemetry/catalog") ? catalog() : data);
  const canvas = h.canvas(), calls = h.calls.length;
  for (const [released, remaining] of [[1, 2], [2, 1]]) {
    h.byId("history-reset").listeners.click();
    h.byId("history-zoom-in").listeners.click();
    canvas.listeners.pointerdown({ pointerId: 1, pointerType: "touch", clientX: 100 });
    canvas.listeners.pointerdown({ pointerId: 2, pointerType: "touch", clientX: 500 });
    canvas.listeners.pointerup({ pointerId: released });
    const before = h.byId("history-view-status").textContent;
    canvas.listeners.pointermove({ pointerId: remaining, buttons: 1, clientX: 250 });
    assert.equal(h.byId("history-view-status").textContent, before);
    assert.equal(h.byId("history-chart-cursor").hidden, true);
    canvas.listeners.pointerup({ pointerId: remaining });
    canvas.listeners.pointermove({ pointerId: remaining, buttons: 0, clientX: 250 });
    assert.equal(h.byId("history-chart-cursor").hidden, false);
  }
  assert.equal(h.calls.length, calls);
  h.context.leaveHistory();
});

test("multi-lane cursor reads every lane, per-lane scales survive zoom and view changes never refetch", async () => {
  const h = await harness(multiHandler({ gapIndex: 1, gapAt: 1 }));
  await h.seriesMode("multi");
  await h.setPairs([["1", "3"], ["1", "4"]]);
  await h.selectRange("", { start: "0", end: "900", bucket: "300" });
  const calls = h.calls.length;
  assert.equal(h.canvas().hidden, false);

  h.byId("history-zoom-in").listeners.click();
  await flush();
  assert.equal(h.run("historyViewState.end - historyViewState.start + 1"), 2);
  const labels = h.drawing.filter(([op]) => op === "fillText").map(part => String(part[1]));
  assert.ok(labels.includes("18"));
  assert.ok(labels.includes("10"));
  assert.ok(labels.includes("118"));
  assert.ok(labels.includes("110"));

  h.canvas().listeners.pointermove({ clientX: 46 });
  await flush();
  const cursor = h.byId("history-chart-cursor");
  assert.equal(cursor.hidden, false);
  assert.match(cursor.textContent, /1:3/);
  assert.match(cursor.textContent, /1:4/);
  assert.match(cursor.textContent, /t=300/);
  assert.match(cursor.textContent, /Unknown \(no samples\)/);

  h.canvas().listeners.pointermove({ clientX: 628 });
  await flush();
  assert.match(h.byId("history-chart-cursor").textContent, /t=600/);
  assert.doesNotMatch(h.byId("history-chart-cursor").textContent, /Unknown \(no samples\)/);

  h.byId("history-reset").listeners.click();
  await flush();
  assert.equal(h.run("historyViewState.start"), 0);
  assert.equal(h.run("historyViewState.end"), 2);
  assert.equal(h.calls.length, calls);
  h.context.leaveHistory();
});

test("Reset after a committed scale change restores the new full window and downloads keep it", async () => {
  const h = await harness(url => {
    if (url.includes("/telemetry/catalog")) return catalog();
    const query = new URL(url, "http://example.test").searchParams;
    const start = Number(query.get("start")), end = Number(query.get("end"));
    const width = Number(query.get("bucket"));
    const buckets = Array.from({ length: Math.ceil((end - start) / width) }, (_, i) =>
      bucket(start + i * width));
    return evidence({ bucket_sec: width, range: range(start, end), buckets });
  });
  await h.context.loadChart(0, 3600, 300);
  h.byId("history-zoom-in").listeners.click();
  h.byId("history-zoom-in").listeners.click();
  await flush();
  assert.ok(h.run("historyViewState.end - historyViewState.start + 1") < 12);

  await h.context.loadChart(0, 1800, 300);
  assert.equal(h.run("historyViewState.start"), 0);
  assert.equal(h.run("historyViewState.end"), 5);
  h.byId("history-zoom-in").listeners.click();
  h.byId("history-reset").listeners.click();
  await flush();
  assert.equal(h.run("historyViewState.start"), 0);
  assert.equal(h.run("historyViewState.end"), 5);

  const link = await h.download("json");
  const file = JSON.parse(await h.blobs.get(link.href).text());
  assert.equal(file.view_scope, "committed_query_not_pan_zoom_view");
  assert.equal(file.query.start, 0);
  assert.equal(file.query.end, 1800);
  assert.equal(file.bucket_total, 6);
  assert.equal(file.buckets.length, 6);
  h.context.leaveHistory();
});

test("wheel, pointer drag and pinch adjust the view without a new request", async () => {
  const data = evidence({ buckets: Array.from({ length: 12 }, (_, i) => bucket(i * 300)) });
  const h = await harness(() => data);
  const calls = h.calls.length;

  h.canvas().listeners.wheel({ deltaY: -1, preventDefault() {} });
  await flush();
  assert.equal(h.run("historyViewState.end - historyViewState.start + 1"), 6);
  h.canvas().listeners.pointerdown({ clientX: 400 });
  h.canvas().listeners.pointermove({ clientX: 100 });
  h.canvas().listeners.pointerup({});
  await flush();
  assert.ok(h.run("historyViewState.start") > 0);

  h.byId("history-reset").listeners.click();
  h.canvas().listeners.wheel({ deltaY: -1, preventDefault() {} });
  await flush();
  assert.equal(h.run("historyViewState.end - historyViewState.start + 1"), 6);

  h.canvas().listeners.pointerdown({ pointerId: 1, clientX: 100 });
  h.canvas().listeners.pointerdown({ pointerId: 2, clientX: 500 });
  h.canvas().listeners.pointermove({ pointerId: 2, clientX: 200 });
  await flush();
  assert.equal(h.run("historyViewState.end - historyViewState.start + 1"), 12);
  h.canvas().listeners.pointerup({ pointerId: 1 });
  h.canvas().listeners.pointerup({ pointerId: 2 });

  assert.equal(h.calls.length, calls);
  h.context.leaveHistory();
});
