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

async function editor(server, { loseResponse = false, holdPost, revision } = {}) {
  const root = new Element("div"), calls = [];
  const info = () => ({ revision: revision === undefined ? server.revision : revision,
    ssid: server.ssid, passphrase_set: !!server.secret, status: "disconnected" });
  const context = vm.createContext({
    console: { error() {} }, state: { config: {} }, setState() {}, t: key => key,
    renderVcConfig() {}, renderSettings() {},
    document: { createElement: tag => new Element(tag),
      createTextNode: text => Object.assign(new Element("text"), { textContent: text }),
      getElementById: () => root },
    fetch: async (url, options = {}) => {
      const route = url.replace("/api/v1", "");
      const body = options.body && JSON.parse(options.body);
      calls.push({ route, body });
      let result = {}, status = 200;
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
  return { calls, all, save, reload,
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
