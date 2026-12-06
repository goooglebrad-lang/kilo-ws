const { test } = require("node:test");
const assert = require("node:assert/strict");
const vm = require("node:vm");
const fs = require("node:fs");
const path = require("node:path");

class Element {
  constructor(tag) {
    this.tag = tag; this.children = []; this.listeners = {};
    this.value = ""; this.textContent = ""; this.checked = false;
  }
  appendChild(child) { this.children.push(child); return child; }
  setAttribute(name, value) { this[name] = value; }
  addEventListener(name, fn) { this.listeners[name] = fn; }
  set innerHTML(value) { this.children = []; }
}

function backend() {
  return { revision: 1, ssid: "Garden", secret: "original-secret" };
}

async function editor(server, { loseResponse = false, holdPost, revision, handler } = {}) {
  const root = new Element("div"), calls = [];
  const legacyRenders = [];
  const info = () => ({ revision: revision === undefined ? server.revision : revision,
    ssid: server.ssid, passphrase_set: !!server.secret, status: "disconnected" });
  const context = vm.createContext({
    console: { error() {} }, state: { config: {} }, setState() {}, t: key => key,
    renderVcConfig() { legacyRenders.push("vc"); }, renderSettings() { legacyRenders.push("settings"); },
    document: { createElement: tag => new Element(tag),
      createTextNode: text => Object.assign(new Element("text"), { textContent: text }),
      getElementById: () => root },
    fetch: async (url, options = {}) => {
      const route = url.replace("/api/v1", "");
      const body = options.body && JSON.parse(options.body);
      calls.push({ route, body });
      const custom = handler && await handler(route);
      if (custom) return custom;
      let result = route === "/config/owner" ? { attached: false } : {}, status = 200;
      if (route === "/config/network") {
        if (body) {
          if (holdPost) await holdPost;
          if (body.expected_revision !== server.revision) {
            status = 409; result = { error: "stale_revision" };
          } else {
            server.revision++;
            server.ssid = body.ssid;
            if (Object.hasOwn(body, "passphrase")) server.secret = body.passphrase;
            if (loseResponse) throw new Error("Connection lost after commit");
            result = info();
          }
        } else result = info();
      }
      return { ok: status === 200, status, json: async () => result };
    },
  });
  for (const file of ["api.js", "sections/configuration.js"]) {
    vm.runInContext(fs.readFileSync(path.join(__dirname, "..", "js", file), "utf8"), context);
  }
  await vm.runInContext("loadConfiguration()", context);
  const all = () => {
    const nodes = [];
    const visit = node => { nodes.push(node); node.children.forEach(visit); };
    visit(root.children[0]); return nodes;
  };
  const save = () => all().find(node => node.tag === "button" && node.textContent === "config_wifi_save");
  const reload = () => all().find(node => node.tag === "button" && node.textContent.startsWith("Reload WiFi"));
  const text = node => [node.textContent, ...node.children.map(text)].join("\n");
  return { calls, all, save, reload, root, legacyRenders, text: () => text(root),
    posts: () => calls.filter(call => call.body),
    ssid: () => all().find(node => node.tag === "input" && !node.type),
    pass: () => all().find(node => node.type === "password"),
    clear: () => all().find(node => node.type === "checkbox"),
    warning: () => all().find(node => node.role === "alert").textContent,
    clickSave: () => save().listeners.click(),
    clickReload: () => reload().listeners.click(),
  };
}

test("real configuration loader binds each editor to its fetched network revision", async () => {
  const server = backend();
  const first = await editor(server), second = await editor(server);
  assert.equal(first.calls.filter(call => call.route === "/config/network").length, 1);
  first.ssid().value = "First editor";
  await first.clickSave();
  assert.deepEqual(first.posts()[0].body, { ssid: "First editor", expected_revision: 1 });
  assert.equal(server.secret, "original-secret");
  assert.equal(server.revision, 2);

  second.clear().checked = true;
  await second.clickSave();
  assert.deepEqual(second.posts()[0].body, { ssid: "Garden", expected_revision: 1, passphrase: "" });
  assert.equal(server.secret, "original-secret");
  assert.equal(server.ssid, "First editor");
  assert.equal(server.revision, 2);
  assert.match(second.warning(), /another editor/);
  assert.equal(second.save().disabled, true);
  assert.equal(second.clear().checked, false);
  await second.clickSave();
  assert.equal(second.posts().length, 1);

  await second.clickReload();
  assert.equal(second.posts().length, 1, "reload never replays a stale clear");
  assert.equal(second.ssid().value, "First editor");
  assert.equal(second.save().disabled, false);
  second.clear().checked = true;
  await second.clickSave();
  assert.equal(second.posts()[1].body.expected_revision, 2);
  assert.equal(server.secret, "");
  assert.equal(server.revision, 3);
});

test("lost response blocks replay until explicit reload and fresh deliberate save", async () => {
  const server = backend();
  const h = await editor(server, { loseResponse: true });
  h.pass().value = "replacement-secret";
  await h.clickSave();
  assert.equal(server.secret, "replacement-secret");
  assert.equal(server.revision, 2);
  assert.equal(h.save().disabled, true);
  assert.equal(h.pass().value, "");
  assert.match(h.warning(), /not confirmed/);
  await h.clickSave();
  assert.equal(h.posts().length, 1);
  await h.clickReload();
  assert.equal(h.posts().length, 1);
  assert.equal(h.pass().value, "");
  assert.equal(h.clear().checked, false);
  assert.equal(h.save().disabled, false);
  assert.equal(h.calls.filter(call => call.route === "/config/network" && !call.body).length, 2);
});

test("in-flight save blocks double submission and reload", async () => {
  const server = backend();
  let release;
  const holdPost = new Promise(resolve => { release = resolve; });
  const h = await editor(server, { holdPost });
  const pending = h.clickSave();
  assert.equal(h.save().disabled, true);
  assert.equal(h.reload().disabled, true);
  await h.clickSave();
  await h.clickReload();
  assert.equal(h.posts().length, 1);
  release();
  await pending;
  assert.equal(server.revision, 2);
  assert.equal(h.save().disabled, false);
});

test("missing, inexact or exhausted revision never enables a network write", async () => {
  for (const revision of [null, "1", -1, 1.5, 0xfffffffe, 0xffffffff, 9007199254740992]) {
    const h = await editor(backend(), { revision });
    assert.equal(h.save().disabled, true);
    await h.clickSave();
    assert.equal(h.posts().length, 0);
  }
});

test("clear and replacement conflict is rejected locally without a POST", async () => {
  const h = await editor(backend());
  h.pass().value = "replacement-secret";
  h.clear().checked = true;
  await h.clickSave();
  assert.equal(h.posts().length, 0);
  assert.equal(h.warning(), "config_wifi_clear_conflict");
  assert.equal(h.save().disabled, false);
});

const response = (body, status = 200) => ({ ok: status === 200, status, json: async () => body });
const ownerZone = id => ({ id, pc_serial: 2147483649, vc_serial: 1, outlet: 0, policy: 2 });
const legacyRoutes = ["/config/zones", "/config/vc", "/config/settings"];

test("attached owner loads revision-pinned pages and never legacy forms", async () => {
  const revision = "9007199254740993", id = "18446744073709551614";
  const h = await editor(backend(), { handler: route => {
    if (route === "/config/owner") return response({ attached: true, available: true, durable: false, revision });
    if (route.startsWith("/config/owner/zones?")) {
      const offset = Number(new URL("http://wc" + route).searchParams.get("offset"));
      assert.equal(new URL("http://wc" + route).searchParams.get("expected_revision"), revision);
      return response({ available: true, revision, offset, total: 5,
        zones: offset === 0 ? [id, "2", "3", "4"].map(ownerZone) : [ownerZone("5")],
        next_offset: offset === 0 ? 4 : null });
    }
  } });
  assert.equal(h.calls.filter(c => c.route.startsWith("/config/owner/zones?")).length, 2);
  assert.equal(h.calls.some(c => legacyRoutes.includes(c.route)), false);
  assert.deepEqual(h.legacyRenders, []);
  assert.match(h.text(), new RegExp("Zone " + id));
  assert.match(h.text(), /Revision: 9007199254740993/);
  assert.match(h.text(), /read-only/);
  assert.equal(h.save().disabled, false, "network revision editor remains usable");
});

test("unavailable attached owner never falls back, even without durable storage", async () => {
  const h = await editor(backend(), { handler: route => route === "/config/owner"
    ? response({ attached: true, available: false, durable: false }) : null });
  assert.equal(h.calls.some(c => legacyRoutes.includes(c.route) || c.route.startsWith("/config/owner/zones?")), false);
  assert.match(h.text(), /status_unavailable/);
  assert.match(h.text(), /config_network_status/);
  assert.equal(h.save().disabled, false);
});

test("only explicit unattached capability permits legacy configuration", async () => {
  const h = await editor(backend());
  assert.deepEqual(h.legacyRenders, ["vc", "settings"]);
  for (const route of legacyRoutes) assert.ok(h.calls.some(c => c.route === route), route);
  for (const capability of [{}, { attached: "false" }]) {
    const unknown = await editor(backend(), { handler: route => route === "/config/owner" ? response(capability) : null });
    assert.equal(unknown.calls.some(c => legacyRoutes.includes(c.route)), false);
    assert.match(unknown.text(), /Owner capability unavailable/);
    assert.equal(unknown.save().disabled, false);
  }
});

test("owner probe failures cannot hide network or provisioning", async () => {
  for (const status of [404, 503]) {
    const h = await editor(backend(), { handler: route => route === "/config/owner"
      ? response({ error: "owner_unavailable" }, status) : null });
    assert.equal(h.calls.some(c => legacyRoutes.includes(c.route)), false);
    assert.match(h.text(), /config_network_status/);
    assert.equal(h.save().disabled, false);
    assert.match(h.text(), new RegExp("HTTP " + status));
  }
});

test("network and provisioning failures are isolated from each other and policies", async () => {
  for (const failed of ["/network", "/config/network", "/config/vc"]) {
    const h = await editor(backend(), { handler: route => route === failed ? response({ error: "unavailable" }, 503) : null });
    assert.match(h.text(), /config_wifi/);
    assert.match(h.text(), /config_network_status/);
    if (failed !== "/config/network") assert.equal(h.save().disabled, false);
    if (failed !== "/config/vc") assert.deepEqual(h.legacyRenders, ["vc", "settings"]);
    assert.match(h.text(), /HTTP 503/);
  }
});

test("invalid or stale owner pages never display partial configuration or fall back", async () => {
  const valid = { available: true, revision: "7", offset: 0, total: 1, next_offset: null, zones: [ownerZone("1")] };
  for (const patch of [
    { revision: "8" }, { offset: 1 }, { total: 37 }, { next_offset: 0 },
    { zones: [ownerZone(9007199254740992)] }, { zones: [ownerZone("0")] },
    { total: 2, next_offset: null }, { available: false },
    { total: 2, zones: [ownerZone("1"), ownerZone("1")] },
  ]) {
    const h = await editor(backend(), { handler: route => {
      if (route === "/config/owner") return response({ attached: true, available: true, revision: "7" });
      if (route.startsWith("/config/owner/zones?")) return response({ ...valid, ...patch });
    } });
    assert.match(h.text(), /Invalid owner/);
    assert.doesNotMatch(h.text(), /Zone 1:/);
    assert.equal(h.calls.some(c => legacyRoutes.includes(c.route)), false);
    assert.equal(h.save().disabled, false);
  }
});

test("later-page conflict discards earlier owner zones without a legacy retry", async () => {
  const h = await editor(backend(), { handler: route => {
    if (route === "/config/owner") return response({ attached: true, available: true, revision: "7" });
    if (route.startsWith("/config/owner/zones?offset=0")) return response({ available: true, revision: "7",
      offset: 0, total: 2, next_offset: 1, zones: [ownerZone("1")] });
    if (route.startsWith("/config/owner/zones?offset=1")) return response({ error: "stale_revision" }, 409);
  } });
  assert.match(h.text(), /HTTP 409/);
  assert.doesNotMatch(h.text(), /Zone 1:/);
  assert.equal(h.calls.some(c => legacyRoutes.includes(c.route)), false);
});
