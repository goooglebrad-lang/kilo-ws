const { test } = require("node:test");
const assert = require("node:assert/strict");
const vm = require("node:vm");
const fs = require("node:fs");
const path = require("node:path");

class Element {
  constructor(tag) { this.tag = tag; this.children = []; this.listeners = {}; this.style = {}; this.value = ""; }
  appendChild(child) { this.children.push(child); return child; }
  addEventListener(name, fn) { this.listeners[name] = fn; }
  setAttribute(name, value) { this[name] = value; }
  set innerHTML(value) { this.children = []; }
}

function harness(overrides = {}) {
  const el = new Element("main"), calls = [];
  let received = 0;
  const routes = {
    "/updates/begin": { status: "staging" },
    "/updates/chunk": options => ({ received: received += options.body.length }),
    "/updates/activate": { status: "active" }, ...overrides,
  };
  const context = vm.createContext({ console, Uint8Array, t: key => key,
    document: { getElementById: () => el, createElement: tag => new Element(tag) },
    fetch: async (url, options) => {
      calls.push({ url, options });
      const route = routes[url.replace("/api/v1", "")];
      const value = typeof route === "function" ? await route(options) : await route;
      if (value instanceof Error) throw value;
      assert.notEqual(value, undefined, "Unexpected request " + url);
      return { ok: !value.httpStatus, status: value.httpStatus || 200, json: async () => value };
    },
  });
  for (const file of ["api.js", "sections/updates.js"]) vm.runInContext(
    fs.readFileSync(path.join(__dirname, "..", "js", file), "utf8"), context, { filename: file });
  const run = text => vm.runInContext(text, context);
  run("loadUpdates()");
  const prepare = (size = 4) => {
    context.image = { name: "firmware.bin", size, arrayBuffer: async () => new Uint8Array(size).fill(7).buffer };
    run("updateState.file = image; updateState.reviewed = true; syncUpdateView()");
  };
  const view = () => run("updateView"), state = () => run("updateState");
  const upload = () => run("runUpload()");
  const activate = () => run("runActivate()");
  return { run, el, context, calls, routes, prepare, view, state, upload, activate };
}

test("role zero is preserved and unsupported targets never fall back to WC", async () => {
  const h = harness();
  assert.equal(h.run("updateRoles.pc"), 0);
  for (const role of ["pc", "vc", "psu", "bogus", "toString", "__proto__"]) {
    h.prepare(); h.context.role = role; h.run("updateState.role = role");
    await h.upload(); assert.equal(h.calls.length, 0);
    assert.match(h.state().message, /Unsupported target|Unknown update role/);
  }
  assert.equal(h.view().roleSel.children.filter(option => option.disabled).length, 3);
});

test("upload needs explicit review and activation is initially disabled", async () => {
  const h = harness(); h.prepare(); h.run("updateState.reviewed = false");
  await h.upload(); await h.activate();
  assert.equal(h.calls.length, 0); assert.equal(h.view().activateBtn.disabled, true);
  assert.match(h.state().message, /Review/);
});

test("invalid version and image bounds fail before reading or dispatch", async () => {
  for (const version of [0, -1, 1.5, NaN, Infinity, 4294967296]) {
    const h = harness(); h.prepare(); h.context.version = version;
    h.run("updateState.version = version"); await h.upload();
    assert.equal(h.calls.length, 0); assert.match(h.state().message, /Version must/);
  }
  for (const size of [0, -1, 257, 4294967296, 1.5, NaN]) {
    const h = harness(); h.prepare(); h.context.image.size = size;
    h.context.image.arrayBuffer = () => { throw new Error("must not read"); };
    await h.upload(); assert.equal(h.calls.length, 0); assert.match(h.state().message, /1 to 256 bytes/);
  }
});

test("WC manifest and byte counts match the fixed backend contracts", async () => {
  const h = harness(); h.prepare(256); h.run("updateState.version = 4294967295");
  await h.upload();
  const manifest = JSON.parse(h.calls[0].options.body);
  assert.equal(manifest.role, 2); assert.equal(manifest.version, 4294967295);
  assert.equal(manifest.length, 256); assert.equal(manifest.hash, h.run("crc32(new Uint8Array(256).fill(7))"));
  assert.equal(h.calls[1].options.body.length, 256);
  assert.equal(h.calls[1].options.headers["Content-Type"], "application/octet-stream");
  assert.equal(h.state().received, 256); assert.equal(h.view().fill.style.width, "100%");
  assert.equal(h.state().phase, "staged"); assert.match(h.state().message, /CRC verification occurs only on activation/);
  assert.equal(h.view().activateBtn.disabled, true); assert.equal(h.calls.length, 2);
});

test("CRC-32 uses the backend IEEE test vector", () => {
  const h = harness(); assert.equal(h.run("crc32(new Uint8Array([49,50,51,52,53,54,55,56,57]))"), 0xCBF43926);
});

test("raw transfer refuses oversized and empty bodies without dispatch", async () => {
  const h = harness();
  for (const length of [0, 4097, 32768]) await assert.rejects(h.run(`postRaw('/updates/chunk', new Uint8Array(${length}))`), /chunk size/);
  assert.equal(h.calls.length, 0);
});

test("input changes clear review and fractional versions are not truncated", () => {
  const h = harness(); h.prepare();
  h.view().verInput.value = "1.5"; h.view().verInput.listeners.change();
  assert.equal(h.state().version, 1.5); assert.equal(h.state().reviewed, false);
  h.run("updateState.reviewed = true"); h.view().fileInput.files = [];
  h.view().fileInput.listeners.change(); assert.equal(h.state().file, null); assert.equal(h.state().reviewed, false);
});

test("file read failure or changed length sends no request", async () => {
  for (const read of [async () => { throw new Error("read failed"); }, async () => new Uint8Array(5).buffer]) {
    const h = harness(); h.prepare(); h.context.image.arrayBuffer = read;
    await h.upload(); assert.equal(h.calls.length, 0); assert.equal(h.state().phase, "idle");
    assert.match(h.state().message, /No update request was sent/);
  }
});

test("busy controls and function guards prevent duplicate or changed transfers", async () => {
  let release;
  const h = harness({ "/updates/begin": new Promise(resolve => { release = resolve; }) });
  h.prepare(); const work = h.upload();
  for (let i = 0; i < 10; i++) await Promise.resolve();
  assert.equal(h.view().roleSel.disabled, true); assert.equal(h.view().fileInput.disabled, true);
  h.view().roleSel.value = "pc"; h.view().roleSel.listeners.change();
  assert.equal(h.state().role, "wc"); await h.upload(); await h.activate();
  assert.equal(h.calls.length, 1);
  h.run("loadUpdates()"); assert.equal(h.view().uploadBtn.disabled, true);
  release({ status: "staging" }); await work;
  assert.equal(h.state().phase, "staged"); assert.equal(h.view().fill.style.width, "100%");
});

test("cancellation is visibly unsupported and has no handler or reset side effect", async () => {
  const h = harness(); h.prepare(); await h.upload();
  const all = node => [node, ...node.children.flatMap(all)];
  const cancel = all(h.el).find(node => node.textContent === "diagnostics_cancel");
  assert.equal(cancel.disabled, true); assert.equal(cancel.listeners.click, undefined);
  assert.equal(h.run("typeof resetUpdate"), "undefined");
  assert.ok(all(h.el).some(node => /Cancellation is unsupported/.test(node.textContent || "")));
  h.run("loadUpdates()"); assert.equal(h.state().received, 4); assert.equal(h.state().phase, "staged");
});

test("unexpected begin or chunk acknowledgements fail closed without retries", async () => {
  for (const routes of [ { "/updates/begin": { status: "active" } },
    { "/updates/chunk": { received: 3 } }, { "/updates/chunk": { received: "4" } },
    { "/updates/chunk": new Error("connection lost") } ]) {
    const h = harness(routes); h.prepare(); await h.upload();
    assert.equal(h.state().phase, "uncertain"); assert.equal(h.state().received, 0);
    assert.equal(h.view().activateBtn.disabled, true); const count = h.calls.length;
    await h.upload(); await h.activate(); assert.equal(h.calls.length, count);
    assert.match(h.state().message, /Backend state may have changed/);
  }
});

test("backend owner rejection is retained rather than mislabeled as unreachable", async () => {
  const h = harness({ "/updates/begin": { httpStatus: 409, error: "unsupported_in_owner_mode" } });
  h.prepare(); await h.upload(); assert.equal(h.calls.length, 1);
  assert.match(h.state().message, /HTTP 409: unsupported_in_owner_mode/);
  assert.doesNotMatch(h.state().message, /status_unreachable/);
});

test("activation requires separate review and does not claim observed firmware", async () => {
  const h = harness(); h.prepare(); await h.upload(); await h.activate();
  assert.equal(h.calls.length, 2);
  h.view().activationReview.checked = true; h.view().activationReview.listeners.change();
  await h.activate(); await h.activate();
  assert.equal(h.calls.length, 3); assert.equal(h.state().phase, "acknowledged");
  assert.match(h.state().message, /Running firmware version and boot success remain unobserved/);
  assert.equal(h.view().activateBtn.disabled, true);
});

test("failed or malformed activation remains uncertain and cannot be replayed", async () => {
  for (const response of [new Error("connection lost"), { status: "staging" }, { httpStatus: 400, error: "hash_mismatch" }]) {
    const h = harness({ "/updates/activate": response }); h.prepare(); await h.upload();
    h.run("updateState.activationReviewed = true"); await h.activate(); await h.activate();
    assert.equal(h.calls.length, 3); assert.equal(h.state().phase, "uncertain");
    assert.match(h.state().message, /Activation outcome is unconfirmed/);
  }
});
