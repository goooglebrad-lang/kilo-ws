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
}
const bucket = (t, patch = {}) => ({ t, count: 2, gaps: 1, min: 0, max: 4, mean: 2, ...patch });
const evidence = (patch = {}) => ({ bucket_sec: 300, uncertain: 3, buckets: [bucket(0), bucket(300)], ...patch });
async function harness(handler = () => evidence()) {
  const root = new Element("div"), calls = [], drawing = [];
  const ctx = new Proxy({}, { get: (_, method) => (...args) => drawing.push([method, ...args]), set: () => true });
  const context = vm.createContext({ AbortController, setTimeout, clearTimeout, console,
    t: key => key, API: "/api/v1", document: { createElement: tag => {
      const el = new Element(tag); if (tag === "canvas") el.getContext = () => ctx; return el;
    } },
    apiResult: async result => { if (!result.ok) throw new Error("offline"); return result.json(); },
    fetch: async (url, options) => {
      calls.push({ url, options }); const data = await handler(url);
      return { ok: !data.httpStatus, json: async () => data };
    },
  });
  for (const file of ["components/chart.js", "sections/history.js"])
    vm.runInContext(fs.readFileSync(path.join(__dirname, "..", "js", file), "utf8"), context);
  context.root = root;
  vm.runInContext("renderHistoryShell(root)", context);
  await context.loadChart();
  const all = () => { const result = []; const visit = n => { result.push(n); n.children.forEach(visit); }; visit(root); return result; };
  return { context, calls, drawing, all, text: () => all().map(n => n.textContent).join("\n"),
    canvas: () => all().find(n => n.tag === "canvas"),
    status: () => all().find(n => n.id === "history-chart-status") };
}

test("telemetry table exposes actual bucket fields, accessible headers and qualified scope", async () => {
  const h = await harness();
  assert.equal(h.status().role, "status");
  assert.equal(h.canvas()["aria-describedby"], h.status().id);
  assert.equal(h.canvas().hidden, false);
  assert.equal(h.all().filter(n => n.tag === "th" && n.scope === "col").length, 7);
  assert.match(h.text(), /equivalent chart data/);
  assert.match(h.text(), /Uncertain-time samples: 3/);
  assert.match(h.text(), /may mix sources/);
  assert.match(h.text(), /complete range coverage and units are not supplied/);
  assert.deepEqual(h.all().find(n => n.tag === "tbody").children[0].children.map(n => n.textContent),
    ["0", "300", "2", "1", "0", "4", "2"]);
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
    evidence({ bucket_sec: 100 }), evidence({ uncertain: -1 }), evidence({ buckets: Array(17).fill(bucket(0)) })]) {
    const h = await harness(() => response);
    assert.match(h.text(), /query unavailable; this is not evidence of empty data/);
    assert.doesNotMatch(h.text(), /No measured samples/);
    assert.equal(h.canvas().hidden, true); assert.equal(h.all().some(n => n.tag === "table"), false);
  }
});

test("sensor query encodes identity, rejects scalar fallback and permits unknown uncertainty", async () => {
  const h = await harness(url => url.includes("device=") ? evidence({ device: "VC-0001", sensor: "moisture", uncertain: undefined }) : evidence());
  await h.context.loadChart(0, 3600, 300, "VC-0001", "moisture");
  assert.match(h.calls.at(-1).url, /device=VC-0001&sensor=moisture/);
  assert.match(h.text(), /Series: VC-0001 \/ moisture/); assert.match(h.text(), /Uncertain-time samples: Unknown/);
  const fallback = await harness();
  await fallback.context.loadChart(0, 3600, 300, "VC-0001", "moisture");
  assert.match(fallback.text(), /Invalid or mismatched/);
});

test("invalid chart parameters are refused before a request", async () => {
  const h = await harness(), count = h.calls.length;
  for (const args of [[0, 0, 300], [0, 100, 0], [NaN, 100, 1], [0, 100, 1.5], [0, 100, 1, "VC-0001"]]) {
    await h.context.loadChart(...args); assert.equal(h.calls.length, count);
    assert.match(h.text(), /query unavailable/);
  }
});

test("new queries and navigation discard pending telemetry without stale success or failure", async () => {
  let release;
  const h = await harness(url => url.includes("start=300") ? new Promise(resolve => { release = resolve; }) : evidence());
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
  const bluePath = h.drawing.slice(h.drawing.findIndex(([op]) => op === "fillText") + 2);
  assert.equal(bluePath.filter(([op]) => op === "lineTo").length, 1);
  assert.equal(h.drawing.flat().some(v => typeof v === "number" && !Number.isFinite(v)), false);
});

test("bucket table remains available when Canvas has no drawing context", async () => {
  const h = await harness(); h.canvas().getContext = () => null;
  await h.context.loadChart();
  assert.match(h.text(), /query succeeded/); assert.ok(h.all().some(n => n.tag === "table"));
});
