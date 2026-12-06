const { test } = require("node:test");
const assert = require("node:assert/strict");
const vm = require("node:vm");
const fs = require("node:fs");
const path = require("node:path");

function api(fetch) {
  const context = vm.createContext({
    fetch,
    document: { createElement: tag => ({ tag }) },
    t: key => key === "status_unreachable" ? "Unreachable" : key,
  });
  vm.runInContext(fs.readFileSync(path.join(__dirname, "../js/api.js"), "utf8"), context);
  return context;
}

test("JSON HTTP errors retain status and body without claiming a transport failure", async () => {
  for (const call of ["getJson('/status')", "postJson('/config', {})"]) {
    const body = { error: "owner_unavailable" };
    const context = api(async () => ({ ok: false, status: 503,
      statusText: "Service Unavailable", json: async () => body }));
    await assert.rejects(vm.runInContext(call, context), error => {
      assert.equal(error.status, 503);
      assert.equal(error.body, body);
      assert.equal(context.errorText(error).textContent, "HTTP 503: owner_unavailable");
      assert.equal(context.errorText(error).className, "error");
      return true;
    });
  }
});

test("non-JSON HTTP errors use the status phrase, including text requests", async () => {
  for (const statusText of ["Service Unavailable", ""]) {
    for (const call of ["getJson('/status')", "getText('/export')"]) {
      const context = api(async () => ({ ok: false, status: 503, statusText,
        json: async () => { throw new SyntaxError("not JSON"); } }));
      await assert.rejects(vm.runInContext(call, context), error => {
        assert.equal(error.status, 503);
        assert.equal(context.errorText(error).textContent,
          "HTTP 503" + (statusText ? " " + statusText : ""));
        return true;
      });
    }
  }
});

test("invalid JSON from a successful HTTP response is not unreachable", async () => {
  const context = api(async () => ({ ok: true, status: 200,
    json: async () => { throw new SyntaxError("not JSON"); } }));
  await assert.rejects(context.getJson('/status'), error => {
    assert.equal(error.status, 200);
    assert.equal(context.errorText(error).textContent, "HTTP 200: Invalid JSON response");
    return true;
  });
});

test("fetch rejections remain transport errors for every request helper", async () => {
  for (const call of ["getJson('/status')", "postJson('/config', {})", "getText('/export')"]) {
    const failure = new TypeError("Failed to fetch");
    const context = api(async () => { throw failure; });
    await assert.rejects(vm.runInContext(call, context), error => {
      assert.equal(error, failure);
      assert.equal(context.errorText(error).textContent, "Unreachable: Failed to fetch");
      return true;
    });
  }
});

test("successful JSON and text requests keep their return values", async () => {
  const body = { ok: true };
  const context = api(async () => ({ ok: true, status: 200,
    json: async () => body, text: async () => "csv data" }));
  assert.equal(await context.getJson('/status'), body);
  assert.equal(await context.postJson('/config', {}), body);
  assert.equal(await context.getText('/export'), "csv data");
});
