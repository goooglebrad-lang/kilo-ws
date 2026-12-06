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
  const el = new Element("main"), calls = [];
  const routes = { "/config/owner": { attached: false, available: false, durable: false },
    "/check-runs": { run_id: 1, status: "idle", planned: [], results: [] } };
  let submit = async () => ({ status: "running" });
  const context = vm.createContext({ document: { getElementById: () => el,
    createElement: tag => new Element(tag), createTextNode: text => {
      const node = new Element("text"); node.textContent = text; return node;
    } }, t: key => key, setState() {}, console,
    fetch: async (url, options = {}) => {
      const route = url.replace("/api/v1", ""); calls.push({ route, ...options });
      const result = options.method === "POST" ? await submit(route, JSON.parse(options.body)) :
        typeof routes[route] === "function" ? await routes[route]() : routes[route];
      if (result instanceof Error) throw result;
      return { ok: !result.httpStatus, status: result.httpStatus || 200, json: async () => result };
    } });
  for (const file of ["api.js", "sections/system-checks.js"]) vm.runInContext(
    fs.readFileSync(path.join(__dirname, "..", "js", file), "utf8"), context);
  const all = (node = el) => [node, ...node.children.flatMap(all)];
  const button = text => all().find(node => node.tag === "button" && node.textContent === text);
  const click = text => button(text).listeners.click();
  const consent = () => all().find(node => node.tag === "input");
  const posts = () => calls.filter(call => call.method === "POST");
  return { el, calls, routes, all, button, click, consent, posts,
    start: () => vm.runInContext("loadSystemChecks()", context),
    submit: fn => { submit = fn; } };
}
const review = "Review selected checks", run = "Confirm and run reviewed checks";

test("presets only select drafts; reviewed nonhydraulic scope is submitted exactly once", async () => {
  const h = harness(); await h.start();
  assert.equal(h.button(run).disabled, true);
  for (const name of ["minimal", "medium", "maximum"]) {
    await h.click("check_preset_" + name); assert.equal(h.posts().length, 0);
    assert.equal(h.button(run).disabled, true);
  }
  await h.click("check_preset_medium"); await h.click(run); assert.equal(h.posts().length, 0);
  await h.click(review);
  assert.match(h.el.textContent, /Reviewed scope: check_stage_electronics_power/);
  await h.click(run);
  assert.deepEqual(JSON.parse(h.posts()[0].body), { checks: [1, 2, 3, 4, 5] });
  assert.equal(h.posts().length, 1); assert.equal(h.button(run).disabled, true);
});

test("hydraulics require fresh opt-in for review but unsupported execution always stays blocked", async () => {
  const h = harness(); await h.start(); await h.click("check_preset_maximum");
  assert.equal(h.consent().checked, false); assert.equal(h.button(review).disabled, true);
  await h.click(review); await h.click(run); assert.equal(h.posts().length, 0);
  h.consent().checked = true; h.consent().listeners.change(); await h.click(review);
  assert.equal(h.button(run).disabled, true); await h.click(run); assert.equal(h.posts().length, 0);
  assert.match(h.el.textContent, /scoped authorization, water\/runtime bounds/);
  await h.click("check_preset_maximum"); assert.equal(h.consent().checked, false);
  await h.click("check_preset_minimal"); await h.click(review);
  await h.click("check_preset_maximum"); await h.click(run); assert.equal(h.posts().length, 0);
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
    await h.click("check_preset_minimal"); await h.click(review); await h.click(run);
    assert.equal(h.button(run).disabled, true); assert.equal(h.posts().length, 0);
    assert.match(h.el.textContent, /availability is unknown/);
    if (owner instanceof Error) assert.match(h.el.textContent, /owner offline/);
  }
});

test("service ownership is checked again after review and gates are not bypassed", async () => {
  for (const owner of [{ attached: true, available: true, durable: true },
    { attached: true, available: false, durable: false }, { available: false, durable: false }]) {
    const h = harness(); await h.start(); await h.click("check_preset_minimal"); await h.click(review);
    assert.equal(h.button(run).disabled, false);
    h.routes["/config/owner"] = owner; await h.click(run);
    assert.equal(h.posts().length, 0); assert.match(h.el.textContent, /unavailable in owner mode/);
    assert.equal(h.button(run).disabled, true);
  }
});

test("busy, HTTP and transport errors are visible, consume review and never auto-retry", async () => {
  for (const response of [{ httpStatus: 409, error: "busy" }, { httpStatus: 503, error: "unsupported" }, new Error("disconnected")]) {
    const h = harness(); h.submit(async () => response); await h.start();
    await h.click("check_preset_minimal"); await h.click(review); await h.click(run);
    assert.match(h.el.textContent, /busy|unsupported|disconnected/);
    assert.match(h.el.textContent, /request may have reached the service/);
    assert.equal(h.button(run).disabled, true); await h.click(run); assert.equal(h.posts().length, 1);
  }
});

test("in-flight start prevents duplicate dispatch and draft changes", async () => {
  let finish;
  const pending = new Promise(resolve => { finish = resolve; });
  const h = harness(); h.submit(() => pending); await h.start();
  await h.click("check_preset_minimal"); await h.click(review);
  const first = h.click(run); await Promise.resolve(); await Promise.resolve();
  await h.click(run); await h.click("check_preset_maximum");
  assert.equal(h.button("check_preset_maximum").disabled, true);
  finish({ status: "running" }); await first;
  assert.equal(h.posts().length, 1); assert.deepEqual(JSON.parse(h.posts()[0].body).checks, [1, 2]);
});

test("run read failure and cancellation errors are rendered in-page", async () => {
  const bad = harness(); bad.routes["/check-runs"] = new Error("check read failed"); await bad.start();
  assert.match(bad.el.textContent, /check read failed/); assert.equal(bad.posts().length, 0);
  const h = harness(); h.routes["/check-runs"].status = "running";
  h.submit(async () => ({ httpStatus: 409, error: "cancel rejected" })); await h.start();
  await h.click("diagnostics_cancel"); assert.match(h.el.textContent, /cancel rejected/);
  assert.equal(h.posts()[0].route, "/check-runs/cancel");
});
