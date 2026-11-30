const { test } = require("node:test");
const assert = require("node:assert/strict");
const vm = require("node:vm");
const fs = require("node:fs");
const path = require("node:path");
class Element {
  constructor() { this.children = []; this.value = ""; this.textContent = ""; this.disabled = false; this.hidden = false; }
  appendChild(child) { this.children.push(child); return child; }
  set innerHTML(value) { this.children = []; }
}
const gen = "c".repeat(64), digest = "b".repeat(64), jid = "a".repeat(32) + ".1";
const fixture = { id: "selected-file", declared_id: "CASE1", config: "default", digest, duration_ms: 10, assertions: 1 };
const catalog = () => ({ scope: "isolated_headless_model", physical_qualification: false, generation: gen, scenarios: [fixture] });
const job = (state = "idle", patch = {}) => ({ available: true, scope: "isolated_headless_model",
  physical_qualification: false, shared_owner_coverage: false, state, reason: "",
  job_id: state === "idle" ? "" : jid, scenario_id: fixture.id, declared_id: fixture.declared_id,
  fixture_digest: digest, catalog_generation: gen, active: ["running", "collecting", "cancelling"].includes(state),
  result_verified: state === "passed" || state === "failed", progress_known: false,
  exit_code: state === "passed" ? 0 : state === "failed" ? 1 : -1,
  output_hex: "", output_truncated: false, output_incomplete: false, ...patch });
const flush = async () => { for (let i = 0; i < 40; ++i) await Promise.resolve(); };
async function harness(handler, liveBase) {
  const ids = ["s-scenario", "s-run", "s-cancel", "s-refresh", "s-job-status", "s-job-output", "scenario-panel", "s-artifact"];
  const elements = Object.fromEntries(ids.map(id => [id, new Element()]));
  const calls = [], polls = new Map(); let latest = job();
  const context = vm.createContext({ API: "/api/v1", console, AbortController, Uint8Array, TextDecoder,
    document: { getElementById: id => elements[id], createElement: () => new Element() },
    window: { addEventListener() {} },
    setTimeout: (fn, ms) => { if (ms !== 1000) return setTimeout(fn, ms); const id = {}; polls.set(id, fn); return id; },
    clearTimeout: id => { if (!polls.delete(id)) clearTimeout(id); },
    fetch: async (url, options = {}) => {
      const call = { path: url.slice(7), body: options.body ? JSON.parse(options.body) : undefined, options }; calls.push(call);
      if (liveBase) return fetch(liveBase + url, options);
      let data = handler && await handler(call);
      if (data === undefined) {
        if (call.path === "/scenarios/catalog") data = catalog();
        else if (call.path === "/scenarios/run") { latest = job("running"); data = latest; }
        else if (call.path === "/scenarios/cancel") { latest = job("cancelling"); data = latest; }
        else data = latest;
      }
      return { ok: !data.httpStatus, status: data.httpStatus || 200, json: async () => data };
    },
  });
  vm.runInContext(fs.readFileSync(path.join(__dirname, "../../testui/js/scenarios.js"), "utf8"), context);
  const dispose = vm.runInContext("bootScenarioJobs()", context); await flush();
  return { calls, elements, dispose, select: value => { elements["s-scenario"].value = value; elements["s-scenario"].onchange(); },
    text: () => elements["s-job-status"].textContent,
    click: async id => { assert.equal(elements[id].disabled, false, id); await elements[id].onclick(); await flush(); },
    poll: async () => { const item = polls.entries().next().value; assert.ok(item, "sequential poll scheduled"); polls.delete(item[0]); await item[1](); await flush(); },
    setLatest: value => { latest = value; } };
}
test("explicit selection posts exact registered identity and never infers a percentage", async () => {
  const h = await harness();
  try {
    assert.equal(h.elements["s-run"].disabled, true);
    assert.equal(h.calls.some(c => c.body), false);
    h.select(fixture.id); await h.click("s-run");
    assert.deepEqual(h.calls.find(c => c.path === "/scenarios/run").body,
      { scenario_id: fixture.id, catalog_generation: gen });
    assert.match(h.text(), /isolated|Isolated/); assert.match(h.text(), /no percentage/);
    assert.equal(h.elements["s-cancel"].disabled, false);
    h.setLatest(job("passed", { output_hex: Buffer.from("actual report").toString("hex") })); await h.poll();
    assert.match(h.text(), /passed/); assert.equal(h.elements["s-job-output"].textContent, "actual report");
    assert.equal(h.elements["s-cancel"].disabled, true);
    const artifact = JSON.parse(decodeURIComponent(h.elements["s-artifact"].href.split(",")[1]));
    assert.equal(artifact.physical_qualification, false); assert.equal(artifact.shared_owner_coverage, false);
  } finally { h.dispose(); }
});
for (const [name, change] of [["wrong fixture", { fixture_digest: "d".repeat(64) }],
  ["fake pass", { result_verified: false }], ["truncated output", { output_truncated: true }],
  ["wrong scope", { shared_owner_coverage: true }], ["invented progress", { progress_known: true }]]) {
  test("rejects " + name + " rather than showing a pass", async () => {
    const h = await harness(c => c.path.startsWith("/scenarios/job") ? job("passed", change) : undefined);
    try { assert.match(h.text(), /unavailable/); assert.equal(h.elements["s-run"].disabled, true); }
    finally { h.dispose(); }
  });
}
test("lost start response performs readback only, not automatic replay", async () => {
  let latest = job();
  const h = await harness(c => {
    if (c.path === "/scenarios/run") { latest = job("running"); throw new Error("lost response"); }
    if (c.path.startsWith("/scenarios/job")) return latest;
  });
  try {
    h.select(fixture.id); await h.click("s-run");
    assert.equal(h.calls.filter(c => c.path === "/scenarios/run").length, 1);
    assert.match(h.text(), /No successful mutation acknowledgement/);
    assert.equal(h.elements["s-cancel"].disabled, false);
    await h.click("s-cancel");
    assert.deepEqual(h.calls.find(c => c.path === "/scenarios/cancel").body, { job_id: jid });
  } finally { h.dispose(); }
});
test("actor refusal remains visible after latest idle readback", async () => {
  const h = await harness(c => c.path === "/scenarios/run" ? { httpStatus: 409, error: "owner_not_quiescent" } : undefined);
  try { h.select(fixture.id); await h.click("s-run"); assert.match(h.text(), /owner_not_quiescent/); }
  finally { h.dispose(); }
});
test("stale catalog and missing runner never trigger a built-in substitute", async () => {
  const h = await harness(c => c.path === "/scenarios/catalog" ? { httpStatus: 503, error: "runner_unavailable" } : undefined);
  try { assert.match(h.text(), /runner_unavailable/); assert.equal(h.elements["s-run"].disabled, true); assert.equal(h.calls.length, 1); }
  finally { h.dispose(); }
});
test("late poll cannot overwrite an explicitly refreshed latest job", async () => {
  let reads = 0, release;
  const h = await harness(c => {
    if (c.path.startsWith("/scenarios/job") && ++reads === 2) return new Promise(resolve => { release = resolve; });
    if (c.path.startsWith("/scenarios/job") && reads >= 3) return job("cancelled", { reason: "newer" });
  });
  try {
    h.select(fixture.id); await h.click("s-run"); const old = h.poll(); await flush();
    await h.click("s-refresh"); release(job("passed")); await old;
    assert.match(h.text(), /cancelled/); assert.match(h.text(), /newer/); assert.doesNotMatch(h.text(), /: passed/);
  } finally { h.dispose(); }
});
test("cancel response cannot switch to a different job", async () => {
  const h = await harness(c => c.path === "/scenarios/cancel" ? job("cancelling", { job_id: "a".repeat(32) + ".2" }) : undefined);
  try {
    h.select(fixture.id); await h.click("s-run"); await h.click("s-cancel");
    assert.equal(h.calls.filter(c => c.path === "/scenarios/cancel").length, 1);
    assert.equal(h.calls.at(-1).path, "/scenarios/job?id=" + jid);
    assert.match(h.text(), /Job identity mismatch/);
  } finally { h.dispose(); }
});
test("polls are sequential while a status request is pending", async () => {
  let reads = 0, release;
  const h = await harness(c => c.path.startsWith("/scenarios/job") && ++reads === 2 ? new Promise(resolve => { release = resolve; }) : undefined);
  try {
    h.select(fixture.id); await h.click("s-run"); const pending = h.poll(); await flush();
    assert.equal(h.calls.filter(c => c.path.startsWith("/scenarios/job")).length, 2);
    release(job("passed")); await pending;
  } finally { h.dispose(); }
});
