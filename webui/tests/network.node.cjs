const { test } = require("node:test");
const assert = require("node:assert/strict");
const vm = require("node:vm");
const fs = require("node:fs");
const path = require("node:path");

class Element {
  constructor(tag, doc) {
    this.tag = tag; this.children = []; this.listeners = {};
    this.value = ""; this.textContent = ""; this.checked = false;
    this.parentNode = null; this._doc = doc || null;
  }
  appendChild(child) { child.parentNode = this; this.children.push(child); return child; }
  setAttribute(name, value) { this[name] = value; }
  addEventListener(name, fn) { this.listeners[name] = fn; }
  focus() { if (this._doc) this._doc.activeElement = this; }
  contains(node) {
    if (node === this) return true;
    return this.children.some(child => child && child.contains && child.contains(node));
  }
  remove() {
    if (!this.parentNode) return;
    const index = this.parentNode.children.indexOf(this);
    if (index >= 0) this.parentNode.children.splice(index, 1);
    this.parentNode = null;
  }
  set innerHTML(value) { this.children = []; }
}

function backend() {
  return { revision: 1, ssid: "Garden", secret: "original-secret" };
}

async function editor(server, opts = {}) {
  const { loseResponse = false, holdPost, revision, handler } = opts;
  const root = new Element("div"), calls = [];
  const legacyRenders = [];
  let now = 0, timerId = 0;
  const timers = new Map();
  const info = () => ({ revision: revision === undefined ? server.revision : revision,
    ssid: server.ssid, passphrase_set: !!server.secret, status: "disconnected",
    persistence_scope: "ephemeral", system_fault: false,
    state: opts.state === undefined ? "connected" : opts.state,
    url: opts.url === undefined ? "" : opts.url,
    write_fenced: opts.fenced === true });
  const doc = {
    activeElement: null, hidden: opts.hidden === true,
    createElement: tag => new Element(tag, doc),
    createTextNode: text => Object.assign(new Element("text", doc), { textContent: text }),
    getElementById: () => root,
  };
  const context = vm.createContext({
    sessionStorage: (() => { const data = new Map(); return { getItem: key => data.has(key) ? data.get(key) : null,
      setItem: (key, value) => data.set(key, String(value)), removeItem: key => data.delete(key) }; })(),
    console: { error() {} },
    state: { connected: true, config: {}, status: opts.status || null, budget: opts.budget || null,
      budgetReceivedAt: opts.budget ? (opts.budgetAt ?? 0) : null }, STATUS_MAX_AGE_MS: 60000,
    statusReceivedAt: opts.status ? 0 : null,
    statusRequestSequence: 0, statusRecordedRequestSequence: null,
    statusClockNow: () => opts.statusFresh === false ? null : (opts.status || null),
    snapshotFresh: () => true,
    setState() {}, t: key => key,
    performance: { now: () => now },
    setTimeout: (fn, delay) => { timers.set(++timerId, { fn, at: now + delay }); return timerId; },
    clearTimeout: id => timers.delete(id),
    AbortController,
    renderVcConfig() { legacyRenders.push("vc"); }, renderSettings() { legacyRenders.push("settings"); },
    document: doc,
    fetch: async (url, options = {}) => {
      const route = url.replace("/api/v1", "");
      const body = options.body && JSON.parse(options.body);
      calls.push({ route, body, options });
      const custom = handler && await handler(route, body, options);
      if (custom) return custom;
      if (route === "/budget") return response(opts.budget || {});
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
  const stateSource = fs.readFileSync(path.join(__dirname, "..", "js", "state.js"), "utf8");
  vm.runInContext(stateSource.slice(stateSource.indexOf("function validBudgetProjection"), stateSource.indexOf("let statusReceivedAt")), context);
  for (const file of ["api.js", "sections/configuration.js"]) {
    vm.runInContext(fs.readFileSync(path.join(__dirname, "..", "js", file), "utf8"), context);
  }
  await vm.runInContext("loadConfiguration()", context);
  await new Promise(resolve => setImmediate(resolve));
  const all = () => {
    const nodes = [];
    const visit = node => { nodes.push(node); node.children.forEach(visit); };
    visit(root.children[0]); return nodes;
  };
  const allDeep = () => {
    const nodes = [];
    const visit = node => { nodes.push(node); node.children.forEach(visit); };
    root.children.forEach(visit); return nodes;
  };
  const save = () => all().find(node => node.tag === "button" && node.textContent === "config_wifi_save");
  const reload = () => all().find(node => node.tag === "button" && node.textContent === "config_wifi_reload");
  const text = node => [node.textContent, ...node.children.map(text)].join("\n");
  const armCard = () => root.children[3];
  const arm = () => armCard().children.find(node => node.tag === "button" && node.textContent === "watering_arm");
  const refreshArm = () => armCard().children.find(node => node.tag === "button" && node.textContent === "config_arm_refresh");
  const setup = id => allDeep().find(node => node["data-check-id"] === id);
  const importCard = () => root.children.find(node => node.id === "config-import");
  const importArea = () => allDeep().find(node => node.tag === "textarea");
  const importValidate = () => allDeep().find(node => node.tag === "button"
    && node.textContent === "config_import_validate");
  const importStatus = () => allDeep().find(node => node["data-import-status"] !== undefined);
  const importText = () => text(importCard());
  const importApply = () => allDeep().find(node => node.tag === "button"
    && node.textContent === "config_import_apply_action");
  const importDialog = () => allDeep().find(node => node.role === "dialog");
  const dialogNodes = () => {
    const dialog = importDialog();
    if (!dialog) return [];
    const nodes = [];
    const visit = node => { nodes.push(node); node.children.forEach(visit); };
    visit(dialog); return nodes;
  };
  const importConfirm = () => dialogNodes().find(node => node.tag === "button"
    && node.textContent === "config_import_apply_confirm");
  const importCancel = () => dialogNodes().find(node => node.tag === "button"
    && node.textContent === "config_import_apply_cancel");
  const importHeading = () => allDeep().find(node => node.id === "config-import-dialog-title");
  const resetCard = () => root.children.find(node => node.id === "config-reset");
  const resetAction = () => allDeep().find(node => node.tag === "button"
    && node.textContent === "config_reset_action");
  const resetDialog = () => allDeep().find(node => node.role === "dialog");
  const resetNodes = () => {
    const dialog = resetDialog();
    if (!dialog) return [];
    const nodes = [];
    const visit = node => { nodes.push(node); node.children.forEach(visit); };
    visit(dialog); return nodes;
  };
  const resetInput = () => resetNodes().find(node => node.tag === "input" && node.type === "text");
  const resetConfirm = () => resetNodes().find(node => node.tag === "button"
    && node.textContent === "config_reset_confirm");
  const resetCancel = () => resetNodes().find(node => node.tag === "button"
    && node.textContent === "config_reset_cancel");
  const resetRefresh = () => resetNodes().find(node => node.tag === "button"
    && node.textContent === "config_reset_refresh");
  const resetExpected = () => resetNodes().find(node => typeof node.textContent === "string"
    && node.textContent.startsWith("config_reset_expected_revision"));
  const typeReset = value => {
    const input = resetInput();
    input.value = value;
    if (input.listeners.input) input.listeners.input();
  };
  return { context, calls, all, allDeep, save, reload, root, legacyRenders, text: () => text(root),
    setup, setupState: id => setup(id) && setup(id)["data-setup-state"],
    setupLink: id => setup(id) && setup(id).children.find(node => node.tag === "a"),
    importCard, importArea, importValidate, importStatus, importText,
    importApply, importDialog, importConfirm, importCancel, importHeading,
    resetCard, resetAction, resetDialog, resetText: () => resetCard() && text(resetCard()),
    resetInput, resetConfirm, resetCancel, resetRefresh, resetExpected, typeReset,
    clickReset: () => resetAction().listeners.click(),
    clickResetConfirm: () => resetConfirm().listeners.click(),
    pressResetEscape: () => {
      const box = resetDialog();
      if (box && box.listeners.keydown) {
        box.listeners.keydown({ key: "Escape", preventDefault() {} });
      }
    },
    active: () => doc.activeElement,
    leave: () => context.leaveConfiguration(),
    clickImport: () => importValidate().listeners.click(),
    clickImportApply: () => importApply().listeners.click(),
    editImport: value => {
      importArea().value = value;
      if (importArea().listeners.input) importArea().listeners.input();
    },
    pressEscape: () => {
      const box = importDialog();
      if (box && box.listeners.keydown) {
        box.listeners.keydown({ key: "Escape", preventDefault() {} });
      }
    },
    arm, refreshArm, armCard, armText: () => text(armCard()),
    clickArm: () => arm().listeners.click(), clickRefreshArm: () => refreshArm().listeners.click(),
    reloadArm: () => context.loadReArmReview(armCard()),
    advance: (ms, fire = true) => {
      now += ms;
      if (fire) for (const [id, timer] of timers) {
        if (timer.at <= now) { timers.delete(id); timer.fn(); }
      }
    },
    posts: () => calls.filter(call => call.body),
    ssid: () => all().find(node => node.tag === "input" && !node.type),
    pass: () => all().find(node => node.type === "password"),
    clear: () => all().find(node => node.type === "checkbox"),
    warning: () => all().find(node => node.role === "alert").textContent,
    clickSave: () => save().listeners.click(),
    clickReload: () => reload().listeners.click(),
  };
}

test("late legacy saves never reload or erase a later Configuration draft", async () => {
  for (const [fn, route] of [["saveVcConfig", "/config/vc"], ["saveSettings", "/config/settings"]]) {
    let release, arrived;
    const pending = new Promise(resolve => { release = resolve; });
    const sent = new Promise(resolve => { arrived = resolve; });
    const h = await editor(backend(), { handler: async (path, body) => {
      if (path === route && body) { arrived(); await pending; return { ok: true, status: 200, json: async () => ({}) }; }
    } });
    h.context.location = { hash: "#configuration" };
    const patch = fn === "saveVcConfig" ? { serial: "VC-1", calib_gain: 1000 } : { poll_period_ms: 10 };
    const save = h.context[fn](patch);
    await sent;
    await h.context[fn](patch);
    assert.equal(h.posts().filter(call => call.route === route).length, 1);
    h.context.location.hash = "#system-checks";
    h.context.location.hash = "#configuration";
    await h.context.loadConfiguration();
    h.importArea().value = "later draft";
    const reads = h.calls.length;
    release(); await save;
    assert.equal(h.importArea().value, "later draft");
    assert.equal(h.calls.length, reads);
    assert.match(h.text(), /config_save_unknown_notice/);
    assert.equal(h.posts().filter(call => call.route === route).length, 1);
  }
});

test("legacy save uncertainty is sticky per operation in either completion order", async () => {
  for (const failed of ["/config/vc", "/config/settings"]) {
    for (const failureFirst of [true, false]) {
      const releases = {};
      const h = await editor(backend(), { handler: async (route, body) => {
        if (body && ["/config/vc", "/config/settings"].includes(route)) {
          await new Promise(resolve => { releases[route] = resolve; });
          if (route === failed) throw new Error("lost response");
          return response({});
        }
      } });
      const vc = h.context.saveVcConfig({ serial: "VC-1", calib_gain: 1000 });
      const settings = h.context.saveSettings({ poll_period_ms: 10 });
      await tick();
      const success = failed === "/config/vc" ? "/config/settings" : "/config/vc";
      releases[failureFirst ? failed : success](); await tick();
      releases[failureFirst ? success : failed](); await Promise.all([vc, settings]);
      assert.match(h.text(), /config_save_unknown_notice/);
      await h.context.loadConfiguration();
      assert.match(h.text(), /config_save_unknown_notice/);
      const op = failed === "/config/vc" ? "vc" : "settings";
      assert.equal(h.context.configurationSaveFenced(op), true);
      assert.equal(h.posts().length, 2);
    }
  }
});

test("legacy save never dispatches when marker storage fails or cannot be verified", async () => {
  for (const storage of [
    { getItem() { throw new Error("denied"); }, setItem() {} },
    { getItem() { return null; }, setItem() { throw new Error("denied"); } },
    { getItem() { return null; }, setItem() {} },
  ]) {
    const h = await editor(backend());
    h.context.sessionStorage = storage;
    await h.context.saveVcConfig({ serial: "VC-1" });
    assert.equal(h.posts().length, 0);
    assert.match(h.text(), /config_save_storage_notice/);
  }
});

test("validated legacy acknowledgements and pre-mutation 400 permit deliberate later saves", async () => {
  const entry = serial => ({ serial, calib_gain: 1000, calib_offset: 0, valve_cycles: 0, valve_open_us: 0,
    tolerance_pct: 10, alarm_pct: 20, diag_pressure_low: 0, diag_pressure_high: 0 });
  const settings = { write_fenced: false, diagnostic_mode: false, battery_alarm_pct: 1, battery_warn_pct: 2,
    pressure_tolerance_pct: 3, pressure_alarm_pct: 4, flow_tolerance_pct: 5, temp_tolerance_mc: 6,
    poll_period_ms: 7, timeout_ms: 8, retry_delay_ms: 9 };
  let reject = true;
  const h = await editor(backend(), { handler: (route, body) => {
    if (!body) return null;
    if (route === "/config/vc") {
      if (reject) { reject = false; return response({ error: "bad_request" }, 400); }
      return response({ ...entry(body.serial), ...body });
    }
    if (route === "/config/settings") return response({ ...settings, ...body });
  } });
  await h.context.saveVcConfig({ serial: "VC-1", calib_gain: -1 });
  assert.match(h.text(), /config_save_rejected_notice/);
  assert.equal(h.context.configurationSaveFenced("vc"), false);
  await h.context.saveVcConfig({ serial: "VC-1", calib_gain: 1000 });
  await h.context.saveVcConfig({ serial: "VC-2", calib_gain: 1000 });
  await h.context.saveSettings({ poll_period_ms: 10 });
  await h.context.saveSettings({ poll_period_ms: 11 });
  assert.equal(h.posts().length, 5);
  assert.equal(h.context.configurationSaveFenced("vc"), false);
  assert.equal(h.context.configurationSaveFenced("settings"), false);
});

test("mismatched acknowledgements and failed marker removal stay fenced", async () => {
  for (const kind of ["identity", "field", "remove"]) {
    const h = await editor(backend(), { handler: (route, body) => {
      if (route !== "/config/vc" || !body) return null;
      return response({ serial: kind === "identity" ? "VC-2" : body.serial,
        calib_gain: kind === "field" ? 2000 : 1000, calib_offset: 0, valve_cycles: 0,
        valve_open_us: 0, tolerance_pct: 10, alarm_pct: 20, diag_pressure_low: 0, diag_pressure_high: 0 });
    } });
    if (kind === "remove") {
      const set = h.context.sessionStorage.setItem;
      h.context.sessionStorage.setItem = (key, value) => { if (value === "done") throw new Error("denied"); set(key, value); };
    }
    await h.context.saveVcConfig({ serial: "VC-1", calib_gain: 1000 });
    assert.equal(h.context.configurationSaveFenced("vc"), true);
    await h.context.saveVcConfig({ serial: "VC-2", calib_gain: 1000 });
    assert.equal(h.posts().length, 1);
    assert.match(h.text(), kind === "remove" ? /config_save_persistence_notice/ : /config_save_unknown_notice/);
  }
});

test("VC not-found stays fenced across empty, fault and changed topology projections", async () => {
  let projection = { bus: "fault", vc_count: 0, vcs: [] };
  const h = await editor(backend(), { handler: (route, body) => {
    if (route === "/network") return response(projection);
    if (route === "/config/vc" && body) {
      if (body.serial === "VC-1") return response({ error: "not_found" }, 404);
      return response({ serial: "VC-2", calib_gain: 1000, calib_offset: 0, valve_cycles: 0,
        valve_open_us: 0, tolerance_pct: 10, alarm_pct: 20, diag_pressure_low: 0, diag_pressure_high: 0 });
    }
  } });
  await h.context.saveVcConfig({ serial: "VC-1", calib_gain: 1000 });
  assert.equal(h.context.configurationSaveFenced("vc"), true);
  await h.context.saveVcConfig({ serial: "VC-2", calib_gain: 1000 });
  assert.equal(h.posts().length, 1);
  await h.context.loadConfiguration();
  assert.equal(h.context.configurationSaveFenced("vc"), true);
  projection = { bus: "ok", vc_count: 0, vcs: [] };
  await h.context.loadConfiguration();
  assert.equal(h.context.configurationSaveFenced("vc"), true);
  projection = { bus: "ok", vc_count: 1, vcs: [{ serial: "VC-2" }] };
  await h.context.loadConfiguration();
  assert.equal(h.context.configurationSaveFenced("vc"), true);
  assert.equal(h.context.sessionStorage.getItem("config-save-uncertain-vc"), "topology");
  await h.context.saveVcConfig({ serial: "VC-1", calib_gain: 1000 });
  assert.equal(h.posts().length, 1);
  await h.context.saveVcConfig({ serial: "VC-2", calib_gain: 1000 });
  assert.equal(h.posts().length, 1);
});

test("settings write fence clears only on a fresh current qualified GET", async () => {
  const settings = { write_fenced: false, diagnostic_mode: false, battery_alarm_pct: 1, battery_warn_pct: 2,
    pressure_tolerance_pct: 3, pressure_alarm_pct: 4, flow_tolerance_pct: 5, temp_tolerance_mc: 6,
    poll_period_ms: 7, timeout_ms: 8, retry_delay_ms: 9 };
  let hold = false, fail = false, release, arrived;
  let waiting = new Promise(resolve => { release = resolve; });
  let received = new Promise(resolve => { arrived = resolve; });
  const h = await editor(backend(), { handler: async (route, body) => {
    if (route !== "/config/settings") return null;
    if (body) return response({ ...settings, ...body, write_fenced: true });
    if (hold) { hold = false; arrived(); await waiting; }
    if (fail) return response({ error: "unavailable" }, 503);
    return response(settings);
  } });
  h.context.location = { hash: "#configuration" };
  hold = true;
  const stale = h.context.loadConfiguration(); await received;
  await h.context.saveSettings({ poll_period_ms: 7 });
  assert.equal(h.context.configurationSaveFenced("settings"), true);
  assert.match(h.text(), /config_save_server_fenced/);
  release(); await stale;
  assert.equal(h.context.configurationSaveFenced("settings"), true);
  fail = true; await h.context.loadConfiguration();
  assert.equal(h.context.configurationSaveFenced("settings"), true);
  fail = false;
  waiting = new Promise(resolve => { release = resolve; });
  received = new Promise(resolve => { arrived = resolve; });
  hold = true;
  const departed = h.context.loadConfiguration(); await received;
  h.context.location.hash = "#system-checks";
  release(); await departed;
  assert.equal(h.context.configurationSaveFenced("settings"), true);
  h.context.location.hash = "#configuration";
  await h.context.loadConfiguration();
  assert.equal(h.context.configurationSaveFenced("settings"), false);
  assert.doesNotMatch(h.text(), /config_save_server_fenced/);
  assert.match(h.text(), /config_save_refresh_notice/);
});

test("overlapping initial and reset policy reads publish only the newest response", async () => {
  for (const oldFirst of [true, false]) {
    let active = false, number = 0;
    const gates = [], arrivals = [];
    const settings = { write_fenced: false, diagnostic_mode: false, battery_alarm_pct: 1, battery_warn_pct: 2,
      pressure_tolerance_pct: 3, pressure_alarm_pct: 4, flow_tolerance_pct: 5, temp_tolerance_mc: 6,
      poll_period_ms: 7, timeout_ms: 8, retry_delay_ms: 9 };
    for (let i = 0; i < 2; i++) {
      let release, arrived;
      gates.push({ wait: new Promise(resolve => { release = resolve; }), release: () => release() });
      arrivals.push({ wait: new Promise(resolve => { arrived = resolve; }), arrived: () => arrived() });
    }
    const h = await editor(backend(), { handler: async (route, body) => {
      if (active && route === "/config/settings" && !body) {
        const index = number++;
        arrivals[index].arrived(); await gates[index].wait;
        return response({ ...settings, poll_period_ms: index + 10 });
      }
    } });
    const rendered = [];
    h.context.setState = patch => Object.assign(h.context.state, patch);
    h.context.renderSettings = (el, value) => { rendered.push(value.poll_period_ms); el.textContent = String(value.poll_period_ms); };
    const card = new Element("div");
    active = true;
    const initial = h.context.loadConfigurationPolicy(card, () => true); await arrivals[0].wait;
    const reset = h.context.loadConfigurationPolicy(card, () => true); await arrivals[1].wait;
    gates[oldFirst ? 0 : 1].release(); await tick();
    gates[oldFirst ? 1 : 0].release(); await Promise.all([initial, reset]);
    assert.deepEqual(rendered, [11]);
    assert.equal(h.context.state.config.settings.poll_period_ms, 11);
  }
});

test("delayed owner rendering never publishes before the caller fence", async () => {
  for (const reason of ["sequence", "route"]) {
    let active = false, release, arrived;
    const pending = new Promise(resolve => { release = resolve; });
    const received = new Promise(resolve => { arrived = resolve; });
    const h = await editor(backend(), { handler: async route => {
      if (!active) return null;
      if (route === "/config/owner") return response({ attached: true, available: true, revision: "1" });
      if (route.startsWith("/config/owner/zones?")) {
        arrived(); await pending;
        return response({ available: true, revision: "1", offset: 0, total: 0, next_offset: null, zones: [] });
      }
    } });
    let current = true, publications = 0;
    h.context.setState = () => { publications++; };
    active = true;
    const card = new Element("div");
    const first = h.context.loadConfigurationPolicy(card, () => current);
    await received;
    if (reason === "sequence") {
      active = false;
      await h.context.loadConfigurationPolicy(new Element("div"), () => true);
      publications = 0;
      active = true;
    } else current = false;
    release(); await first;
    assert.equal(publications, 0);
    assert.equal(card.children.length, 0);
    const isolated = new Element("div");
    const result = await h.context.renderOwnerConfiguration(isolated,
      { attached: true, available: true, revision: "1" }, () => true);
    assert.equal(result.zones.length, 0);
    assert.equal(publications, 0);
  }
});

test("terminal marker verification failure retains a visible persistence warning", async () => {
  const h = await editor(backend(), { handler: (route, body) => route === "/config/vc" && body ? response({
    serial: body.serial, calib_gain: 1000, calib_offset: 0, valve_cycles: 0, valve_open_us: 0,
    tolerance_pct: 10, alarm_pct: 20, diag_pressure_low: 0, diag_pressure_high: 0 }) : null });
  const store = h.context.sessionStorage, read = store.getItem, set = store.setItem;
  let terminal = false;
  store.setItem = (key, value) => { if (terminal) throw new Error("restore denied"); set(key, value); if (value === "done") terminal = true; };
  store.getItem = key => { if (terminal) throw new Error("verification denied"); return read(key); };
  await h.context.saveVcConfig({ serial: "VC-1", calib_gain: 1000 });
  assert.match(h.text(), /config_save_persistence_notice/);
  assert.equal(h.context.configurationSaveFenced("vc"), true);
  assert.equal(read("config-save-uncertain-vc"), "done");
});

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
  assert.match(second.warning(), /config_wifi_conflict/);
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
  assert.match(h.warning(), /config_wifi_save_unknown/);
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

test("invalid plaintext paste is blocked before insertion and preserves both drafts", async () => {
  const h = await editor(backend());
  h.ssid().value = "SSID draft";
  h.pass().value = "secret draft";
  for (const [input, key] of [[h.ssid(), "config_wifi_ssid_invalid"],
    [h.pass(), "config_wifi_passphrase_invalid"]]) {
    for (const text of ["part\r\nsecret", "part\0secret", "part\ud800"]) {
      let blocked = false;
      input.listeners.paste({ clipboardData: { types: ["text/plain"], getData: () => text },
        preventDefault() { blocked = true; } });
      assert.equal(blocked, true);
      assert.equal(h.warning(), key);
      assert.equal(h.ssid().value, "SSID draft");
      assert.equal(h.pass().value, "secret draft");
      assert.equal(h.text().includes(text), false);
    }
    let blocked = false;
    input.listeners.paste({ clipboardData: { types: ["text/plain"], getData: () => "valid" },
      preventDefault() { blocked = true; } });
    assert.equal(blocked, false);
  }
  assert.equal(h.posts().length, 0);
});

test("malformed network acknowledgements are ambiguous and cannot be replayed", async () => {
  const valid = { revision: 2, ssid: "Garden", passphrase_set: true,
    persistence_scope: "ephemeral", write_fenced: false, system_fault: false,
    state: "connected", status: "disconnected", url: "" };
  for (const result of [null, {}, { ...valid, revision: 1 }, { ...valid, revision: 3 },
    { ...valid, ssid: "other" }, { ...valid, passphrase_set: false },
    { ...valid, persistence_scope: "other" }, { ...valid, write_fenced: 0 },
    { ...valid, system_fault: null }, { ...valid, state: null },
    { ...valid, status: null }, { ...valid, url: null }]) {
    const h = await editor(backend(), { handler: (route, body) =>
      route === "/config/network" && body ? response(result) : null });
    h.pass().value = "replacement-secret";
    await h.clickSave();
    assert.match(h.warning(), /config_wifi_save_unknown/);
    assert.equal(h.pass().value, "");
    assert.equal(h.save().disabled, true);
    await h.clickSave();
    assert.equal(h.posts().length, 1);
    await h.clickReload();
    assert.equal(h.posts().length, 1);
    assert.equal(h.save().disabled, false);
  }
});

test("omitted passphrase acknowledgements preserve either known credential state", async () => {
  for (const prior of [false, true]) {
    for (const acknowledged of [false, true]) {
      const server = backend();
      server.secret = prior ? "original-secret" : "";
      const h = await editor(server, { handler: (route, body) =>
        route === "/config/network" && body ? response({ revision: 2, ssid: body.ssid,
          passphrase_set: acknowledged, persistence_scope: "ephemeral", write_fenced: false,
          system_fault: false, state: "connected", status: "disconnected", url: "" }) : null });
      await h.clickSave();
      assert.deepEqual(h.posts()[0].body, { ssid: "Garden", expected_revision: 1 });
      if (prior === acknowledged) {
        assert.equal(h.save().disabled, false);
        assert.equal(h.warning(), "");
      } else {
        assert.equal(h.save().disabled, true);
        assert.equal(h.warning(), "config_wifi_save_unknown");
        await h.clickSave();
        assert.equal(h.posts().length, 1);
        await h.clickReload();
        assert.equal(h.posts().length, 1);
        assert.equal(h.save().disabled, false);
      }
    }
  }
});

test("credential preflight rejects invalid UTF-8 byte lengths and characters without changing drafts", async () => {
  const h = await editor(backend());
  for (const value of ["", "a".repeat(33), "é".repeat(17), "😀".repeat(9),
    "a\0b", "a\x1fb", "a\x7fb", "a\ud800", "a\udc00"]) {
    h.ssid().value = value;
    h.pass().value = "private-draft";
    await h.clickSave();
    assert.equal(h.warning(), "config_wifi_ssid_invalid");
    assert.equal(h.ssid().value, value);
    assert.equal(h.pass().value, "private-draft");
    assert.equal(h.posts().length, 0);
  }
  h.ssid().value = "Garden";
  for (const value of ["a".repeat(7), "a".repeat(65), "é".repeat(33),
    "1234567\0", "1234567\x1f", "1234567\x7f", "1234567\ud800", "1234567\udc00"]) {
    h.pass().value = value;
    await h.clickSave();
    assert.equal(h.warning(), "config_wifi_passphrase_invalid");
    assert.equal(h.pass().value, value);
    assert.equal(h.text().includes(value), false);
    assert.equal(h.posts().length, 0);
  }
});

test("credential preflight sends valid boundaries unchanged and retains empty passphrase intent", async () => {
  for (const [ssid, pass] of [[" ", "12345678"], ["é".repeat(16), "😀".repeat(16)],
    ["😀".repeat(8), "é".repeat(4)], ["a".repeat(32), "a".repeat(64)]]) {
    const h = await editor(backend());
    h.ssid().value = ssid;
    h.pass().value = pass;
    await h.clickSave();
    assert.deepEqual(h.posts()[0].body, { ssid, passphrase: pass, expected_revision: 1 });
  }
  const h = await editor(backend());
  h.ssid().value = "  SSID  ";
  await h.clickSave();
  assert.deepEqual(h.posts()[0].body, { ssid: "  SSID  ", expected_revision: 1 });
  h.clear().checked = true;
  await h.clickSave();
  assert.deepEqual(h.posts()[1].body, { ssid: "  SSID  ", expected_revision: 2, passphrase: "" });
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
  assert.match(h.text(), new RegExp("config_zone_label " + id));
  assert.match(h.text(), /config_revision: 9007199254740993/);
  assert.match(h.text(), /config_owner_readonly/);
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
    assert.match(unknown.text(), /config_owner_capability_unavailable/);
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
    assert.match(h.text(), /config_owner_(page|zone|continuation)_invalid/);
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

const armOwner = { attached: true, available: true, ready: true,
  revision: "9007199254740993", effective_revision: "9007199254740993" };
// GET /control/readiness has no `authority` member. Eligibility is independent.
const armReadiness = { readable: true, global_ready: true,
  effective_revision: armOwner.revision, observed_at_us: "10000000",
  eligibility_complete: false, admission_eligible: false, reasons: [], selected_zone: null };

function armBackend(override = () => null) {
  return async (route, body, options) => {
    const custom = await override(route, body, options);
    if (custom) return custom;
    if (route === "/config/owner") return response({ ...armOwner });
    if (route === "/control/readiness") return response({ ...armReadiness });
    if (route === "/control/arm") return response({ ...armOwner });
    if (route.startsWith("/config/owner/zones?")) return response({ available: true,
      revision: armOwner.revision, offset: 0, total: 0, next_offset: null, zones: [] });
  };
}

test("Arm uses the real global diagnostic contract and exact reviewed revision, without claiming eligibility", async () => {
  const h = await editor(backend(), { handler: armBackend() });
  assert.equal(h.arm().disabled, false);
  assert.match(h.armText(), /config_arm_scope/);
  assert.match(h.armText(), /config_arm_global_ready: true/);
  assert.doesNotMatch(h.armText(), /config_arm_ready/);
  await h.clickArm();
  assert.deepEqual(h.posts().map(call => call.body), [{ expected_revision: armOwner.revision }]);
  assert.match(h.armText(), /watering_arm_ack 9007199254740993/);
  assert.equal(h.arm().disabled, true, "acknowledgement never renews review");
  await h.clickArm();
  assert.equal(h.posts().length, 1);
  assert.equal(h.calls.filter(call => call.route === "/control/readiness").length, 1, "no automatic review after POST");
  const probes = h.calls.filter(call => call.route === "/config/owner" || call.route === "/control/readiness").length;
  await h.clickRefreshArm();
  assert.equal(h.posts().length, 1, "explicit review never replays Arm");
  assert.equal(h.calls.filter(call => call.route === "/config/owner" || call.route === "/control/readiness").length, probes + 2);
  assert.equal(h.arm().disabled, false);
});

test("Arm fails closed for unavailable owner, malformed, inhibited and revision-mismatched readiness", async () => {
  const cases = [
    ["/config/owner", { ...armOwner, attached: false }],
    ["/config/owner", { ...armOwner, available: false }],
    ["/config/owner", { ...armOwner, ready: false }],
    ["/config/owner", { ...armOwner, revision: 9007199254740992 }],
    ["/config/owner", { ...armOwner, revision: "18446744073709551616" }],
    ["/config/owner", { ...armOwner, effective_revision: "1" }],
    ...[
      { readable: false }, { effective_revision: "1" }, { observed_at_us: -1 },
      { observed_at_us: "-1" }, { observed_at_us: "18446744073709551616" },
      { global_ready: "true" }, { global_ready: undefined }, { selected_zone: {} },
      { reasons: null }, { reasons: [{}] }, { reasons: [{ scope: "zone", code: "disabled" }] },
      { reasons: [{ scope: "global", code: "busy" }] },
      { global_ready: false, reasons: [{ scope: "global", code: "busy" }] },
    ].map(patch => ["/control/readiness", { ...armReadiness, ...patch }]),
  ];
  for (const [route, value] of cases) {
    const h = await editor(backend(), { handler: armBackend(p => p === route ? response(value) : null) });
    assert.equal(h.arm().disabled, true, JSON.stringify(value));
    await h.clickArm();
    assert.equal(h.posts().length, 0);
    assert.equal(h.save().disabled, false, "independent provisioning remains usable");
  }
});

test("Arm review expiry blocks clicks even before the expiry timer runs; old samples cannot renew it", async () => {
  let observed = armReadiness.observed_at_us;
  const h = await editor(backend(), { handler: armBackend(route => route === "/control/readiness"
    ? response({ ...armReadiness, observed_at_us: observed }) : null) });
  h.advance(5000, false);
  await h.clickArm();
  assert.equal(h.posts().length, 0);
  assert.match(h.armText(), /expired/);
  await h.clickRefreshArm();
  assert.equal(h.arm().disabled, true, "repeated old sample cannot rejuvenate review");
  observed = "10000001";
  await h.clickRefreshArm();
  assert.equal(h.arm().disabled, false);
  h.advance(5000);
  assert.equal(h.arm().disabled, true);
  assert.match(h.armText(), /expired/);
  observed = "10000000";
  await h.clickRefreshArm();
  assert.equal(h.arm().disabled, true, "regressing sample fails closed");
});

test("single action lock blocks Arm and review during POST, including replaced and stale controls", async () => {
  let release;
  const pendingPost = new Promise(resolve => { release = resolve; });
  const h = await editor(backend(), { handler: armBackend(async route => {
    if (route === "/control/arm") { await pendingPost; return response({ ...armOwner }); }
  }) });
  const oldArm = h.arm(), oldRefresh = h.refreshArm();
  const pending = h.clickArm();
  assert.equal(h.arm().disabled, true);
  assert.equal(h.refreshArm().disabled, true);
  const count = h.calls.length;
  await h.clickArm();
  await h.clickRefreshArm();
  assert.equal(h.calls.length, count);
  await h.reloadArm();
  assert.equal(h.arm().disabled, true);
  await h.clickRefreshArm();
  await oldArm.listeners.click();
  await oldRefresh.listeners.click();
  assert.equal(h.calls.length, count);
  release();
  await pending;
  assert.equal(h.posts().length, 1);
  assert.match(h.armText(), /watering_arm_ack/, "replacement receives the pending action's outcome");
  await h.clickRefreshArm();
  assert.equal(h.arm().disabled, false);
  await h.reloadArm();
  await h.reloadArm();
  assert.equal(h.armCard().children.filter(node => node.tag === "h3").length, 1);
  assert.equal(h.armCard().children.filter(node => node.tag === "button").length, 2);
  await oldArm.listeners.click();
  assert.equal(h.posts().length, 1, "detached controls cannot send after a fresh review");
});

test("pending review blocks overlapping requests and expires based on request start, not arrival", async () => {
  let hold = false, release;
  const pendingRead = new Promise(resolve => { release = resolve; });
  const h = await editor(backend(), { handler: armBackend(async route => {
    if (hold && route === "/control/readiness") {
      await pendingRead;
      return response({ ...armReadiness, observed_at_us: "10000001" });
    }
  }) });
  hold = true;
  const pending = h.clickRefreshArm();
  const count = h.calls.length;
  await h.clickRefreshArm();
  await h.clickArm();
  assert.equal(h.calls.length, count);
  h.advance(5000);
  release();
  await pending;
  assert.equal(h.arm().disabled, true);
  assert.equal(h.posts().length, 0);
});

test("rejected, lost and malformed Arm responses require explicit review and never replay", async () => {
  for (const outcome of ["conflict", "unsupported", "lost", "http", "malformed", "mismatch", "invalid-json"]) {
    const h = await editor(backend(), { handler: armBackend(route => {
      if (route !== "/control/arm") return null;
      if (outcome === "lost") throw new Error("Connection lost after commit");
      if (outcome === "conflict" || outcome === "unsupported") return response({ error: outcome }, 409);
      if (outcome === "http") return response({ error: "io" }, 503);
      if (outcome === "invalid-json") return { ok: true, status: 200, json: async () => { throw new Error("Invalid JSON"); } };
      return response(outcome === "mismatch" ? { ...armOwner, effective_revision: "1" } : {});
    }) });
    await h.clickArm();
    assert.equal(h.arm().disabled, true, outcome);
    assert.equal(h.refreshArm().disabled, false);
    assert.match(h.armText(), outcome === "conflict" || outcome === "unsupported" ? /config_arm_rejected/ : /config_arm_unknown/);
    assert.doesNotMatch(h.armText(), /watering_arm_ack/);
    await h.clickArm();
    assert.equal(h.posts().length, 1);
    await h.clickRefreshArm();
    assert.equal(h.posts().length, 1, "review never replays " + outcome);
    assert.equal(h.arm().disabled, false);
  }
});

test("failed explicit review cannot retain a previously enabled Arm", async () => {
  let fail = false;
  const h = await editor(backend(), { handler: armBackend(route => fail && route === "/control/readiness"
    ? response({ error: "unavailable" }, 503) : null) });
  assert.equal(h.arm().disabled, false);
  fail = true;
  await h.clickRefreshArm();
  assert.equal(h.arm().disabled, true);
  assert.match(h.armText(), /unavailable/);
  await h.clickArm();
  assert.equal(h.posts().length, 0);
});

test("card replacement during a lost Arm response preserves uncertainty without replay", async () => {
  let release;
  const pendingPost = new Promise(resolve => { release = resolve; });
  const h = await editor(backend(), { handler: armBackend(async route => {
    if (route === "/control/arm") {
      await pendingPost;
      throw new Error("Response lost after commit");
    }
  }) });
  const pending = h.clickArm();
  await h.reloadArm();
  release();
  await pending;
  assert.match(h.armText(), /config_arm_unknown/);
  assert.equal(h.arm().disabled, true);
  assert.equal(h.refreshArm().disabled, false);
  await h.clickArm();
  assert.match(h.armText(), /config_arm_unknown/, "disabled clicks cannot erase uncertainty");
  assert.equal(h.posts().length, 1);
});

test("conflict requires a newly fetched and reviewed revision before a deliberate second Arm", async () => {
  let revision = armOwner.revision, attempt = 0;
  const h = await editor(backend(), { handler: armBackend((route, body, options) => {
    if (route === "/control/arm") {
      attempt++;
      if (attempt === 1) { revision = "9007199254740994"; return response({ error: "stale" }, 409); }
      assert.equal(body.expected_revision, revision);
      return response({ ...armOwner, revision, effective_revision: revision });
    }
    if (route === "/config/owner") return response({ ...armOwner, revision, effective_revision: revision });
    if (route === "/control/readiness") {
      assert.equal(options.cache, "no-store");
      return response({ ...armReadiness, effective_revision: revision, observed_at_us: revision });
    }
  }) });
  await h.clickArm();
  assert.match(h.armText(), /rejected/);
  await h.clickArm();
  assert.equal(attempt, 1);
  await h.clickRefreshArm();
  assert.equal(attempt, 1, "refresh does not submit the new revision");
  assert.match(h.armText(), /effective_revision=9007199254740994/);
  await h.clickArm();
  assert.equal(attempt, 2);
  assert.match(h.armText(), /watering_arm_ack 9007199254740994/);
});

test("local access panel shows the reported URL without a fake QR image", async () => {
  const h = await editor(backend(), { url: "http://192.168.4.1/" });
  assert.match(h.text(), /config_wifi_url: http:\/\/192\.168\.4\.1\//);
  assert.match(h.text(), /Provisioning state: connected|config_access_state: connected/);
  const code = h.all().find(node => node.tag === "code");
  assert.equal(code.textContent, "http://192.168.4.1/");
  const copy = h.all().find(node => node.tag === "button" && node.textContent === "config_access_copy");
  assert.equal(copy.disabled, true); // no clipboard in this VM
  assert.equal(h.text().includes("[QR]"), false);
  assert.equal(h.posts().length, 0);
});

test("local access panel fails closed for a non-http URL and shows the write fence", async () => {
  const hostile = await editor(backend(), { url: "javascript:alert(1)" });
  assert.match(hostile.text(), /config_wifi_no_url/);
  assert.equal(hostile.all().some(node => node.tag === "code"), false);
  assert.equal(hostile.text().includes("javascript:"), false);
  const fenced = await editor(backend(), { url: "http://10.0.0.2/", fenced: true });
  assert.match(fenced.text(), /config_access_fenced/);
});

function setupRoutes(overrides = {}) {
  const base = {
    "/network": { bus: "ok", pc_count: 1, vc_count: 1, pcs: [], vcs: [] },
    "/config/zones": { configured: true, zones: [{ id: "1", vcs: [{ serial: 1 }] }] },
    "/config/vc": { vcs: [{ serial: 1, calib_gain: 1000, calib_offset: 0 }] },
    "/config/settings": {},
  };
  return route => {
    if (Object.hasOwn(overrides, route)) {
      const value = overrides[route];
      return value === null ? null : response(value);
    }
    return Object.hasOwn(base, route) ? response(base[route]) : null;
  };
}

const setupStatus = { time_valid: true, time_epoch_s: 1700000000, time_offset_min: 0 };
const setupBudget = { tank_known: true, uncertain: false, spendable_ul: "0" };
const setupIds = ["local-access", "controller-time", "discovery", "mapping", "tank", "calibration"];

test("setup checklist reports all complete from loaded data and never arms", async () => {
  const h = await editor(backend(), { state: "connected", url: "http://10.0.0.2/",
    status: setupStatus, budget: setupBudget, handler: setupRoutes() });
  for (const id of setupIds) assert.equal(h.setupState(id), "complete", id);
  assert.match(h.text(), /config_setup_complete/);
  assert.doesNotMatch(h.text(), /config_setup_disarmed/);
  const link = h.setupLink("controller-time");
  assert.equal(link.href, "#system-checks");
  assert.equal(link["data-return"], "#configuration");
  assert.equal(link.title, "config_setup_return_hint");
  assert.equal(h.posts().length, 0);
});

test("setup checklist marks one incomplete prerequisite and stays disarmed", async () => {
  const h = await editor(backend(), { state: "disconnected", url: "http://10.0.0.2/",
    status: setupStatus, budget: setupBudget, handler: setupRoutes() });
  assert.equal(h.setupState("local-access"), "incomplete");
  for (const id of setupIds.filter(id => id !== "local-access")) {
    assert.equal(h.setupState(id), "complete", id);
  }
  assert.ok(h.allDeep().some(node => node.role === "alert"
    && node.textContent === "config_setup_disarmed"));
  assert.doesNotMatch(h.text(), /config_setup_complete/);
});

test("setup checklist marks a missing projection unavailable and stays disarmed", async () => {
  const h = await editor(backend(), { state: "connected", url: "http://10.0.0.2/",
    status: setupStatus, handler: setupRoutes() });
  assert.equal(h.setupState("tank"), "unavailable");
  for (const id of setupIds.filter(id => id !== "tank")) {
    assert.equal(h.setupState(id), "complete", id);
  }
  assert.match(h.text(), /config_setup_disarmed/);
  assert.doesNotMatch(h.text(), /config_setup_complete/);
});

test("setup checklist treats a stale status receipt as unavailable, not complete", async () => {
  const h = await editor(backend(), { state: "connected", url: "http://10.0.0.2/",
    status: setupStatus, statusFresh: false, budget: setupBudget, handler: setupRoutes() });
  assert.equal(h.setupState("controller-time"), "unavailable");
  assert.match(h.text(), /config_setup_disarmed/);
  assert.doesNotMatch(h.text(), /config_setup_complete/);
});

test("setup time expires while open and budget refresh cannot restore false completion", async () => {
  const h = await editor(backend(), { state: "connected", url: "http://10.0.0.2/",
    status: setupStatus, budget: setupBudget, handler: setupRoutes() });
  assert.equal(h.setupState("controller-time"), "complete");
  assert.match(h.text(), /config_setup_complete/);
  h.advance(30000);
  await h.context.loadConfigurationBudget();
  h.advance(29999);
  assert.equal(h.setupState("controller-time"), "complete");
  h.advance(1);
  assert.equal(h.setupState("controller-time"), "unavailable");
  assert.equal(h.setupState("tank"), "complete");
  assert.match(h.text(), /config_setup_disarmed/);
  await h.context.loadConfigurationBudget();
  assert.equal(h.setupState("controller-time"), "unavailable");
  assert.equal(h.setupState("tank"), "complete");
  assert.doesNotMatch(h.text(), /config_setup_complete/);
  for (const id of ["local-access", "discovery", "mapping", "calibration"]) assert.equal(h.setupState(id), "complete");
  assert.equal(h.posts().length, 0);
});

test("setup time responds to status changes and cancels deadline on hide or departure", async () => {
  for (const gap of ["hidden", "route"]) {
    const h = await editor(backend(), { state: "connected", url: "http://10.0.0.2/",
      status: setupStatus, budget: setupBudget, handler: setupRoutes() });
    assert.notEqual(vm.runInContext("configurationTimeExpiry", h.context), null);
    h.context.state.status = { time_valid: false };
    h.context.configurationBudgetConnectionChanged();
    assert.equal(h.setupState("controller-time"), "incomplete");
    h.context.state.status = setupStatus;
    h.context.statusReceivedAt = 0;
    h.context.configurationBudgetConnectionChanged();
    assert.equal(h.setupState("controller-time"), "complete");
    if (gap === "hidden") { h.context.document.hidden = true; h.context.suspendConfigurationBudget(); }
    else { h.context.currentRoute = () => "dashboard"; h.leave(); }
    assert.equal(h.setupState("controller-time"), "unavailable");
    assert.equal(vm.runInContext("configurationTimeExpiry", h.context), null);
    h.context.configurationBudgetConnectionChanged();
    assert.equal(vm.runInContext("configurationTimeExpiry", h.context), null);
    h.advance(60000);
    assert.equal(h.setupState("controller-time"), "unavailable");
    assert.equal(h.posts().length, 0);
  }
});

test("resumed setup accepts only post-resume status requests, including invalid-time reports", async () => {
  for (const result of [true, false]) {
    const h = await editor(backend(), { state: "connected", url: "http://10.0.0.2/",
      status: setupStatus, budget: setupBudget, handler: setupRoutes() });
    h.context.statusRequestSequence = 5;
    h.advance(10);
    h.context.document.hidden = true;
    h.context.suspendConfigurationBudget();
    h.context.document.hidden = false;
    h.context.resumeConfigurationTime();
    assert.equal(h.setupState("controller-time"), "unavailable");
    h.context.state.status = { ...setupStatus, time_valid: result };
    h.context.statusReceivedAt = 10;
    h.context.statusRecordedRequestSequence = 5;
    h.context.configurationBudgetConnectionChanged();
    assert.equal(h.setupState("controller-time"), "unavailable");
    h.context.statusRecordedRequestSequence = 6;
    h.context.configurationBudgetConnectionChanged();
    assert.equal(h.setupState("controller-time"), result ? "complete" : "incomplete");
    h.advance(60000);
    assert.equal(h.setupState("controller-time"), "unavailable");
    assert.equal(h.posts().length, 0);
  }
});

test("resume status fence survives departure and re-entry until post-resume evidence", async () => {
  for (const result of [true, false]) {
    const h = await editor(backend(), { state: "connected", url: "http://10.0.0.2/",
      status: setupStatus, budget: setupBudget, handler: setupRoutes() });
    h.context.statusRequestSequence = 5;
    h.context.document.hidden = true;
    h.context.suspendConfigurationBudget();
    h.context.document.hidden = false;
    h.context.resumeConfigurationTime();
    h.context.currentRoute = () => "dashboard";
    h.leave();
    h.context.currentRoute = () => "configuration";
    await h.context.loadConfiguration();
    await new Promise(resolve => setImmediate(resolve));
    assert.equal(h.setupState("controller-time"), "unavailable");
    h.context.state.status = { ...setupStatus, time_valid: result };
    h.context.statusReceivedAt = 0;
    h.context.statusRecordedRequestSequence = 5;
    h.context.configurationBudgetConnectionChanged();
    assert.equal(h.setupState("controller-time"), "unavailable");
    h.context.statusRecordedRequestSequence = 6;
    h.context.configurationBudgetConnectionChanged();
    assert.equal(h.setupState("controller-time"), result ? "complete" : "incomplete");
    assert.equal(h.posts().length, 0);
  }
});

test("inactive and repeated page suspensions fence later Configuration visits without reads", async () => {
  const h = await editor(backend(), { status: setupStatus, budget: setupBudget, handler: setupRoutes() });
  h.context.currentRoute = () => "control";
  h.leave();
  let requests = 0;
  h.context.refreshStatusClock = () => { requests++; };
  for (const sequence of [5, 8]) {
    h.context.statusRequestSequence = sequence;
    h.context.document.hidden = true;
    h.context.suspendConfigurationBudget();
    h.context.document.hidden = false;
    h.context.resumeConfigurationTime();
    assert.equal(requests, 0);
  }
  h.context.currentRoute = () => "configuration";
  await h.context.loadConfiguration();
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(h.setupState("controller-time"), "unavailable");
  h.context.statusRecordedRequestSequence = 8;
  h.context.configurationBudgetConnectionChanged();
  assert.equal(h.setupState("controller-time"), "unavailable");
  h.context.statusRecordedRequestSequence = 9;
  h.context.configurationBudgetConnectionChanged();
  assert.equal(h.setupState("controller-time"), "complete");
  h.leave();
  assert.equal(vm.runInContext("configurationTimeExpiry", h.context), null);
  assert.equal(h.posts().length, 0);
});

test("hidden initial page fences status started before first visible resume", async () => {
  const h = await editor(backend(), { hidden: true, status: setupStatus, budget: setupBudget, handler: setupRoutes() });
  assert.equal(h.setupState("controller-time"), "unavailable");
  h.context.statusRequestSequence = 3;
  h.context.statusRecordedRequestSequence = 3;
  h.context.document.hidden = false;
  h.context.resumeConfigurationTime();
  assert.equal(h.setupState("controller-time"), "unavailable");
  h.context.statusRecordedRequestSequence = 4;
  h.context.configurationBudgetConnectionChanged();
  assert.equal(h.setupState("controller-time"), "complete");
});

test("stale invalid status is unavailable even without a suspension", async () => {
  const h = await editor(backend(), { status: { time_valid: false }, budget: setupBudget, handler: setupRoutes() });
  assert.equal(h.setupState("controller-time"), "incomplete");
  h.advance(60000);
  assert.equal(h.setupState("controller-time"), "unavailable");
});

test("setup tank cannot complete from malformed, uncertain or expired ledger evidence", async () => {
  for (const [budget, budgetAt] of [
    [{ tank_known: true }, 0],
    [{ ...setupBudget, spendable_ul: "01" }, 0],
    [{ ...setupBudget, spendable_ul: "18446744073709551616" }, 0],
    [{ ...setupBudget, uncertain: true }, 0],
  ]) {
    const h = await editor(backend(), { state: "connected", url: "http://10.0.0.2/",
      status: setupStatus, budget, budgetAt, handler: setupRoutes() });
    assert.equal(h.setupState("tank"), "unavailable");
    assert.doesNotMatch(h.text(), /config_setup_complete/);
    assert.equal(h.posts().length, 0);
  }
  const h = await editor(backend(), { state: "connected", url: "http://10.0.0.2/",
    status: setupStatus, budget: setupBudget, handler: setupRoutes() });
  assert.equal(h.setupState("tank"), "complete");
  h.advance(60000);
  assert.equal(h.setupState("tank"), "unavailable");
});

test("configuration budget deadline and lifecycle fence abort-resistant replies without retries", async () => {
  for (const gap of ["deadline", "hidden", "route", "transport"]) {
    let resolveBudget, reads = 0, signal;
    const h = await editor(backend(), { status: setupStatus, handler: (route, body, options) => {
      if (route === "/budget") {
        reads++;
        signal = options.signal;
        return new Promise(resolve => { resolveBudget = resolve; });
      }
      return setupRoutes()(route);
    } });
    assert.equal(reads, 1);
    if (gap === "deadline") h.advance(60000);
    if (gap === "hidden") { h.context.document.hidden = true; h.context.suspendConfigurationBudget(); }
    if (gap === "route") { h.context.currentRoute = () => "dashboard"; h.leave(); }
    if (gap === "transport") { h.context.state.connected = false; h.context.configurationBudgetConnectionChanged(); }
    assert.equal(signal.aborted, true);
    resolveBudget(response(setupBudget));
    await new Promise(resolve => setImmediate(resolve));
    assert.equal(h.setupState("tank"), "unavailable");
    h.context.document.hidden = false;
    h.context.state.connected = true;
    h.context.currentRoute = () => "configuration";
    h.context.configurationBudgetConnectionChanged();
    assert.equal(reads, 1);
    assert.equal(h.posts().length, 0);
  }
});

test("setup checklist shows masked credential intent without secret text", async () => {
  const server = backend();
  const h = await editor(server, { state: "connected", url: "http://10.0.0.2/",
    status: setupStatus, budget: setupBudget, handler: setupRoutes() });
  assert.match(h.text(), /config_wifi_keep_pass/);
  assert.match(h.text(), /config_wifi_clear_pass/);
  assert.equal(h.text().includes(server.secret), false);
  assert.equal(h.posts().length, 0);
});

const importDoc = overrides => Object.assign({ format: "irr.config.export", schema: 1,
  units: "ul_us", source_revision: "41", source_highwater: "41",
  identity: "a".repeat(64), expected_revision: "41", zones: [] }, overrides);
const importReply = diff => ({ revision: "41", valid: true, field: "import", reason: "valid",
  count: 4, permission: false, reservation: false, identity: "digest_match", diff });

test("import review posts the exact pasted export and renders only the server diff", async () => {
  const diff = { added_count: 1, removed_count: 1, changed_count: 1, added: ["12"],
    removed: ["3"], changed: [{ id: "7", fields: ["policy", "dose_ul"] }] };
  const h = await editor(backend(), { handler: route =>
    route === "/config/owner/import/validate" ? response(importReply(diff)) : null });
  const pasted = importDoc();
  const text = JSON.stringify(pasted);
  h.importArea().value = text;
  await h.clickImport();
  assert.equal(h.importStatus()["data-import-status"], "valid");
  assert.deepEqual(h.posts().map(call => call.route), ["/config/owner/import/validate"]);
  assert.deepEqual(h.posts()[0].body, pasted);
  const shown = h.importText();
  assert.match(shown, /config_import_status_valid/);
  assert.match(shown, /config_import_count: 4/);
  assert.match(shown, /config_import_identity: config_import_identity_digest_match/);
  assert.match(shown, /config_import_added \(1\)[\s\S]*config_import_zone 12/);
  assert.match(shown, /config_import_removed \(1\)[\s\S]*config_import_zone 3/);
  assert.match(shown, /config_import_changed \(1\)[\s\S]*config_import_zone 7: policy, dose_ul/);
  assert.doesNotMatch(shown, /config_import_stale_note/);
});

test("invalid and stale results never claim valid and keep the prior diff visibly stale", async () => {
  let mode = "valid";
  const diff = { added_count: 1, removed_count: 1, changed_count: 1, added: ["12"],
    removed: ["3"], changed: [{ id: "7", fields: ["policy"] }] };
  const h = await editor(backend(), { handler: route => {
    if (route !== "/config/owner/import/validate") return null;
    if (mode === "stale") return response({ error: "stale" }, 409);
    if (mode === "invalid") return response({ valid: false, field: "identity",
      reason: "identity_mismatch", count: 0, permission: false, reservation: false,
      identity: "mismatch" });
    return response(importReply(diff));
  } });
  h.importArea().value = JSON.stringify(importDoc());
  await h.clickImport();
  assert.equal(h.importStatus()["data-import-status"], "valid");

  mode = "invalid";
  h.importArea().value = JSON.stringify(importDoc({ expected_revision: "42" }));
  await h.clickImport();
  assert.equal(h.importStatus()["data-import-status"], "invalid");
  let shown = h.importText();
  assert.match(shown, /config_import_status_invalid/);
  assert.doesNotMatch(shown, /config_import_status_valid/);
  assert.match(shown, /config_import_identity: config_import_identity_mismatch/);
  assert.match(shown, /config_import_stale_note/);
  for (const id of ["12", "3", "7"]) assert.match(shown, new RegExp("config_import_zone " + id));

  mode = "stale";
  await h.clickImport();
  assert.equal(h.importStatus()["data-import-status"], "stale");
  shown = h.importText();
  assert.match(shown, /config_import_status_stale/);
  assert.doesNotMatch(shown, /config_import_status_valid/);
  assert.match(shown, /config_import_stale_note/);
  assert.match(shown, /config_import_zone 7: policy/);
  assert.equal(h.posts().length, 3);
});

test("an oversize paste is a typed local refusal with no request", async () => {
  const h = await editor(backend(), { handler: route =>
    route === "/config/owner/import/validate" ? response(importReply({ added_count: 0,
      removed_count: 0, changed_count: 0, added: [], removed: [], changed: [] })) : null });
  h.importArea().value = JSON.stringify(importDoc({ padding: "x".repeat(33000) }));
  await h.clickImport();
  assert.equal(h.importStatus()["data-import-status"], "oversize");
  assert.match(h.importText(), /config_import_local_oversize/);
  assert.equal(h.posts().length, 0);
});

test("malformed JSON and a foreign shape are typed local refusals with no request", async () => {
  const h = await editor(backend(), { handler: route =>
    route === "/config/owner/import/validate" ? response(importReply({ added_count: 0,
      removed_count: 0, changed_count: 0, added: [], removed: [], changed: [] })) : null });
  h.importArea().value = "{not json";
  await h.clickImport();
  assert.equal(h.importStatus()["data-import-status"], "malformed");
  assert.equal(h.posts().length, 0);
  h.importArea().value = JSON.stringify({ format: "something.else" });
  await h.clickImport();
  assert.equal(h.importStatus()["data-import-status"], "shape");
  assert.equal(h.posts().length, 0);
});

const importDiff = () => ({ added_count: 1, removed_count: 1, changed_count: 1, added: ["12"],
  removed: ["3"], changed: [{ id: "7", fields: ["policy", "dose_ul"] }] });
const applySuccess = () => response({ revision: "42", count: 4, committed: true, durable: true });
const tick = () => new Promise(resolve => setImmediate(resolve));

const validImportHandler = applyReply => route => {
  if (route === "/config/owner/import/validate") return response(importReply(importDiff()));
  if (route === "/config/owner/import/apply") return applyReply();
  return null;
};

test("Apply stays hidden until a valid review and is disabled for other outcomes", async () => {
  let mode = "valid";
  const h = await editor(backend(), { handler: route => {
    if (route !== "/config/owner/import/validate") return null;
    if (mode === "stale") return response({ error: "stale" }, 409);
    if (mode === "invalid") return response({ valid: false, field: "identity",
      reason: "identity_mismatch", count: 0, permission: false, reservation: false,
      identity: "mismatch" });
    return response(importReply(importDiff()));
  } });
  assert.equal(h.importApply().hidden, true);
  assert.equal(h.importApply().disabled, true);

  h.importArea().value = JSON.stringify(importDoc());
  await h.clickImport();
  assert.equal(h.importStatus()["data-import-status"], "valid");
  assert.equal(h.importApply().hidden, false);
  assert.equal(h.importApply().disabled, false);

  mode = "invalid";
  await h.clickImport();
  assert.equal(h.importApply().hidden, true);
  assert.equal(h.importApply().disabled, true);

  mode = "stale";
  await h.clickImport();
  assert.equal(h.importApply().hidden, true);
  assert.equal(h.importApply().disabled, true);
  assert.deepEqual(h.posts().map(call => call.route),
    ["/config/owner/import/validate", "/config/owner/import/validate", "/config/owner/import/validate"]);
});

test("the confirmation dialog summarizes the validated diff and focuses Cancel", async () => {
  const h = await editor(backend(), { handler: validImportHandler(applySuccess) });
  h.importArea().value = JSON.stringify(importDoc());
  await h.clickImport();
  h.clickImportApply();

  const dialog = h.importDialog();
  assert.ok(dialog, "dialog is present");
  assert.equal(dialog.role, "dialog");
  assert.equal(dialog["aria-modal"], "true");
  assert.equal(dialog["aria-labelledby"], h.importHeading().id);
  assert.equal(h.active(), h.importCancel(), "initial focus is Cancel");
  const shown = h.importText();
  assert.match(shown, /config_import_apply_dialog_title/);
  assert.match(shown, /config_import_count: 4/);
  assert.match(shown, /config_import_apply_expected_revision: 41/);
  assert.match(shown, /config_import_identity: config_import_identity_digest_match/);
  assert.match(shown, /config_import_added \(1\): 12/);
  assert.match(shown, /config_import_removed \(1\): 3/);
  assert.match(shown, /config_import_changed \(1\): 7/);
  assert.match(shown, /config_import_apply_warning/);
  assert.equal(h.posts().some(call => call.route === "/config/owner/import/apply"), false);
});

test("Escape and Cancel dismiss the dialog without sending apply", async () => {
  const h = await editor(backend(), { handler: validImportHandler(applySuccess) });
  h.importArea().value = JSON.stringify(importDoc());
  await h.clickImport();

  h.clickImportApply();
  assert.ok(h.importDialog());
  h.pressEscape();
  assert.equal(h.importDialog(), undefined);
  assert.equal(h.active(), h.importApply(), "focus returns to the Apply trigger");
  assert.equal(h.posts().some(call => call.route === "/config/owner/import/apply"), false);

  h.clickImportApply();
  h.importCancel().listeners.click();
  assert.equal(h.importDialog(), undefined);
  assert.equal(h.active(), h.importApply());
  assert.equal(h.posts().some(call => call.route === "/config/owner/import/apply"), false);
  assert.deepEqual(h.posts().map(call => call.route), ["/config/owner/import/validate"]);
});

test("confirm sends exactly one apply POST with the frozen reviewed document", async () => {
  const h = await editor(backend(), { handler: validImportHandler(applySuccess) });
  const reviewed = importDoc();
  const reviewedText = JSON.stringify(reviewed);
  h.importArea().value = reviewedText;
  await h.clickImport();
  assert.equal(h.importApply().disabled, false);

  // A changed textarea without an input event must still not alter the frozen body.
  h.importArea().value = JSON.stringify(importDoc({ expected_revision: "42" }));
  h.clickImportApply();
  await h.importConfirm().listeners.click();

  const applies = h.calls.filter(call => call.route === "/config/owner/import/apply");
  assert.equal(applies.length, 1);
  assert.deepEqual(applies[0].body, reviewed);
  assert.equal(applies[0].body.expected_revision, "41");
  assert.equal(applies[0].options.body, reviewedText, "posts the frozen string byte for byte");
});

test("double-click on confirm is deduplicated to one apply request", async () => {
  const h = await editor(backend(), { handler: validImportHandler(applySuccess) });
  h.importArea().value = JSON.stringify(importDoc());
  await h.clickImport();
  h.clickImportApply();
  const confirm = h.importConfirm();
  confirm.listeners.click();
  confirm.listeners.click();
  await tick();
  assert.equal(h.calls.filter(call => call.route === "/config/owner/import/apply").length, 1);
});

test("success renders the committed revision, count and durable flag with the diff kept", async () => {
  const h = await editor(backend(), { handler: validImportHandler(applySuccess) });
  h.importArea().value = JSON.stringify(importDoc());
  await h.clickImport();
  h.clickImportApply();
  await h.importConfirm().listeners.click();

  assert.equal(h.importStatus()["data-import-status"], "applied");
  const shown = h.importText();
  assert.match(shown, /config_import_status_applied/);
  assert.match(shown, /config_import_apply_committed: 42/);
  assert.match(shown, /config_import_count: 4/);
  assert.match(shown, /config_import_apply_durable: config_import_apply_durable_yes/);
  assert.match(shown, /config_import_added \(1\)[\s\S]*config_import_zone 12/);
  assert.match(shown, /config_import_changed \(1\)[\s\S]*config_import_zone 7/);
  assert.doesNotMatch(shown, /config_import_stale_note/);
  assert.equal(h.importApply().disabled, true);
  assert.equal(h.importApply().hidden, false);
  assert.equal(h.calls.filter(call => call.route === "/config/owner/import/validate").length, 1,
    "no automatic re-validation");
  assert.equal(h.calls.filter(call => call.route === "/config/owner/import/apply").length, 1,
    "no automatic retry");
});

test("busy and stale apply failures preserve the diff and require revalidation", async () => {
  let failure = "busy";
  const h = await editor(backend(), { handler: route => {
    if (route === "/config/owner/import/validate") return response(importReply(importDiff()));
    if (route === "/config/owner/import/apply") {
      if (failure === "busy") return response({ error: "busy" }, 503);
      if (failure === "invalid") return response({ error: "invalid" }, 400);
      return response({ error: "stale" }, 409);
    }
    return null;
  } });
  const document = JSON.stringify(importDoc());
  h.importArea().value = document;

  for (const [type, expectedKey, expectedStatus] of [["busy", /config_import_apply_failed_busy/, "unavailable"],
    ["stale", /config_import_apply_failed_stale/, "stale"],
    ["invalid", /config_import_apply_failed_invalid/, "invalid"]]) {
    failure = type;
    h.importArea().value = document;
    await h.clickImport();
    assert.equal(h.importApply().disabled, false);
    h.clickImportApply();
    await h.importConfirm().listeners.click();

    assert.notEqual(h.importStatus()["data-import-status"], "applied");
    assert.doesNotMatch(h.importText(), /config_import_apply_committed/);
    assert.match(h.importText(), expectedKey);
    assert.match(h.importText(), /config_import_apply_requires_revalidation/);
    assert.match(h.importText(), /config_import_zone 12/);
    assert.match(h.importText(), /config_import_zone 7/);
    assert.equal(h.importStatus()["data-import-status"], expectedStatus);
    assert.doesNotMatch(h.importText(), /config_import_reason: valid/,
      "a failed apply never reuses the successful validation reason");
    assert.equal(h.importApply().disabled, true);
    const applies = h.calls.filter(call => call.route === "/config/owner/import/apply").length;
    h.clickImportApply();
    assert.equal(h.calls.filter(call => call.route === "/config/owner/import/apply").length, applies,
      "a failed review cannot be applied again without revalidation");
  }
  assert.equal(h.calls.filter(call => call.route === "/config/owner/import/apply").length, 3);
});

test("editing the textarea after validation marks the review stale and disables Apply", async () => {
  const h = await editor(backend(), { handler: validImportHandler(applySuccess) });
  h.importArea().value = JSON.stringify(importDoc());
  await h.clickImport();
  assert.equal(h.importApply().disabled, false);

  h.editImport(JSON.stringify(importDoc({ expected_revision: "42" })));
  assert.equal(h.importStatus()["data-import-status"], "stale");
  assert.equal(h.importApply().disabled, true);
  assert.match(h.importText(), /config_import_stale_note/);
  h.clickImportApply();
  assert.equal(h.calls.some(call => call.route === "/config/owner/import/apply"), false);

  h.importArea().value = JSON.stringify(importDoc());
  await h.clickImport();
  assert.equal(h.importStatus()["data-import-status"], "valid");
  assert.equal(h.importApply().disabled, false);
});

test("section teardown aborts an in-flight apply and ignores its late response", async () => {
  let release;
  const held = new Promise(resolve => { release = resolve; });
  const h = await editor(backend(), { handler: route => {
    if (route === "/config/owner/import/validate") return response(importReply(importDiff()));
    if (route === "/config/owner/import/apply") return held;
    return null;
  } });
  h.importArea().value = JSON.stringify(importDoc());
  await h.clickImport();
  h.clickImportApply();
  h.importConfirm().listeners.click();
  await tick();

  const applies = h.calls.filter(call => call.route === "/config/owner/import/apply");
  assert.equal(applies.length, 1);
  h.leave();
  assert.equal(applies[0].options.signal.aborted, true, "in-flight apply is aborted");

  release(applySuccess());
  await tick();
  await tick();
  assert.equal(h.importStatus()["data-import-status"], "valid");
  assert.doesNotMatch(h.importText(), /config_import_apply_committed/);
  assert.equal(h.importApply().disabled, true);
});

const resetOwner = { attached: true, available: true, ready: true,
  revision: "41", effective_revision: "41" };
function resetBackend(opts = {}) {
  let revision = opts.revision || "41";
  const zones = () => response({ available: true, revision, offset: 0, total: 0,
    next_offset: null, zones: [] });
  return {
    get revision() { return revision; },
    set revision(value) { revision = value; },
    handler: async route => {
      if (route === "/config/owner") {
        if (opts.ownerStatus) {
          return response(opts.owner || { error: "owner_unavailable" }, opts.ownerStatus);
        }
        return response(Object.assign({}, resetOwner,
          { revision, effective_revision: revision }, opts.owner));
      }
      if (route.startsWith("/config/owner/zones?")) return zones();
      if (route === "/config/owner/import/reset") {
        if (opts.reset) return opts.reset();
        revision = "42";
        return response({ revision, count: 0, committed: true, durable: true });
      }
      return null;
    },
  };
}
const resetPosts = h => h.calls.filter(call => call.route === "/config/owner/import/reset");

test("reset after ownership changes preserves legacy policy drafts without a refresh", async () => {
  for (const refreshWouldFail of [false, true]) {
    const fixture = resetBackend();
    const setup = setupRoutes();
    let attached = false, committed = false, refreshRequests = 0;
    const h = await editor(backend(), { state: "connected", url: "http://10.0.0.2/", status: setupStatus, budget: setupBudget,
      handler: async (route, body, options) => {
      if (route === "/config/owner" && !attached) return response({ attached: false });
      if (route === "/config/owner" && committed) {
        refreshRequests++;
        if (refreshWouldFail) return response({ error: "unavailable" }, 503);
      }
      const result = await fixture.handler(route, body, options);
      if (route === "/config/owner/import/reset") committed = true;
      return result || setup(route);
    } });
    assert.equal(h.setupState("mapping"), "complete");
    assert.equal(h.setupState("calibration"), "complete");
    h.context.state.config = { zones: { prior: true }, vcConfig: { prior: true }, settings: { prior: true },
      owner: { prior: true }, ownerZones: [1], network: { retained: true } };
    h.context.setState = patch => Object.assign(h.context.state, patch);
    const card = h.root.children[2];
    const draft = new Element("input"); draft.value = "unsaved policy"; card.appendChild(draft);
    let staleInvalidations = 0;
    await h.context.loadConfigurationPolicy(card, () => false, () => { staleInvalidations++; });
    assert.equal(staleInvalidations, 0);
    assert.equal(h.setupState("mapping"), "complete");
    attached = true;
    await h.clickReset(); h.typeReset("RESET"); await h.clickResetConfirm();
    await tick();
    assert.equal(resetPosts(h).length, 1);
    assert.equal(refreshRequests, 0);
    assert.equal(draft.value, "unsaved policy");
    assert.ok(card.contains(draft));
    assert.match(h.text(), /config_policy_refresh_blocked/);
    assert.equal(h.setupState("mapping"), "unavailable");
    assert.equal(h.setupState("calibration"), "unavailable");
    assert.equal(h.setupState("discovery"), "complete");
    assert.match(h.text(), /config_setup_disarmed/);
    assert.doesNotMatch(h.text(), /config_setup_complete/);
    for (const key of ["zones", "vcConfig", "settings", "owner", "ownerZones"]) assert.equal(h.context.state.config[key], null);
    assert.equal(h.context.state.config.network.retained, true);
  }
});

test("reset policy refresh ignores a response after the live hash leaves Configuration", async () => {
  const fixture = resetBackend();
  let afterReset = false, release, arrived;
  const pending = new Promise(resolve => { release = resolve; });
  const received = new Promise(resolve => { arrived = resolve; });
  const h = await editor(backend(), { handler: async (route, body, options) => {
    if (route === "/config/owner" && afterReset) {
      afterReset = false; arrived(); await pending;
    }
    const result = await fixture.handler(route, body, options);
    if (route === "/config/owner/import/reset") afterReset = true;
    return result;
  } });
  h.context.location = { hash: "#configuration" };
  let publications = 0;
  h.context.setState = () => { publications++; };
  await h.clickReset(); h.typeReset("RESET"); await h.clickResetConfirm();
  await received;
  const count = h.calls.length;
  h.context.location.hash = "#system-checks";
  release(); await tick(); await tick();
  assert.equal(publications, 0);
  assert.equal(h.calls.length, count);
  assert.equal(resetPosts(h).length, 1);
});

test("reset action fails closed without a readable owner revision and offers nothing", async () => {
  const owners = [
    { attached: false, available: true, revision: "41" },
    { attached: true, available: false, revision: "41" },
    { attached: true, available: true },
    { attached: true, available: true, revision: 41 },
    { attached: true, available: true, revision: "01" },
    { attached: true, available: true, revision: "18446744073709551616" },
  ];
  for (const owner of owners) {
    const h = await editor(backend(), { handler: route => {
      if (route === "/config/owner") return response(owner);
      if (route.startsWith("/config/owner/zones?")) {
        return response({ available: true, revision: typeof owner.revision === "string"
          ? owner.revision : "41", offset: 0, total: 0, next_offset: null, zones: [] });
      }
      return null;
    } });
    await h.clickReset();
    assert.equal(h.resetDialog(), undefined, JSON.stringify(owner));
    assert.match(h.resetText(), /config_reset_revision_unavailable/);
    assert.equal(resetPosts(h).length, 0);
  }
  const failed = await editor(backend(), { handler: route => route === "/config/owner"
    ? response({ error: "owner_unavailable" }, 503) : null });
  await failed.clickReset();
  assert.equal(failed.resetDialog(), undefined);
  assert.match(failed.resetText(), /config_reset_revision_unavailable/);
  assert.equal(resetPosts(failed).length, 0);
});

test("reset dialog shows the fetched revision and gates confirm on the exact typed phrase", async () => {
  const fixture = resetBackend();
  const h = await editor(backend(), { handler: fixture.handler });
  await h.clickReset();
  assert.ok(h.resetDialog());
  assert.equal(h.resetDialog().role, "dialog");
  assert.equal(h.resetDialog()["aria-modal"], "true");
  assert.equal(h.active(), h.resetCancel(), "initial focus is Cancel");
  assert.equal(h.resetExpected().textContent, "config_reset_expected_revision: 41");
  const shown = h.resetText();
  for (const key of ["config_reset_warning_zones", "config_reset_warning_scopes",
    "config_reset_warning_preserved", "config_reset_warning_active",
    "config_reset_warning_irreversible", "config_reset_phrase_hint"]) {
    assert.match(shown, new RegExp(key));
  }
  assert.equal(h.resetConfirm().disabled, true);
  h.typeReset("reset");
  assert.equal(h.resetConfirm().disabled, true, "lowercase phrase is not accepted");
  h.typeReset("RESET ");
  assert.equal(h.resetConfirm().disabled, true, "trailing space is not accepted");
  h.typeReset("RESET");
  assert.equal(h.resetConfirm().disabled, false);
  await h.clickResetConfirm();
  assert.equal(resetPosts(h).length, 1, "typing alone never sends; explicit confirm sends once");
  assert.deepEqual(resetPosts(h)[0].body,
    { expected_revision: "41", confirm: "RESET_IRRIGATION" });
  assert.equal(resetPosts(h)[0].options.body,
    '{"expected_revision":"41","confirm":"RESET_IRRIGATION"}');
  assert.equal(resetPosts(h)[0].options.method, "POST");
});

test("Cancel and Escape dismiss the reset dialog without sending anything", async () => {
  const h = await editor(backend(), { handler: resetBackend().handler });
  await h.clickReset();
  h.typeReset("RESET");
  h.resetCancel().listeners.click();
  assert.equal(h.resetDialog(), undefined);
  assert.equal(h.active(), h.resetAction(), "focus returns to the reset trigger");
  assert.equal(resetPosts(h).length, 0);

  await h.clickReset();
  assert.ok(h.resetDialog());
  h.pressResetEscape();
  assert.equal(h.resetDialog(), undefined);
  assert.equal(h.active(), h.resetAction());
  assert.equal(resetPosts(h).length, 0);
});

test("confirmed reset renders the committed revision, emptiness and preservation", async () => {
  const fixture = resetBackend();
  const h = await editor(backend(), { handler: fixture.handler });
  await h.clickReset();
  h.typeReset("RESET");
  await h.clickResetConfirm();
  assert.equal(fixture.revision, "42");
  const shown = h.resetText();
  assert.match(shown, /config_reset_success: 42/);
  assert.match(shown, /config_reset_count: 0/);
  assert.match(shown, /config_import_apply_durable: config_import_apply_durable_yes/);
  assert.match(shown, /config_reset_success_empty/);
  assert.doesNotMatch(shown, /config_reset_failed_/);
  assert.equal(resetPosts(h).length, 1);
  assert.equal(h.resetConfirm().disabled, true, "success does not offer another implicit reset");
});

test("stale reset failure is typed, refreshes only on explicit retry and never claims success", async () => {
  let mode = "stale";
  const fixture = resetBackend({ reset: () => {
    if (mode === "stale") return response({ error: "stale" }, 409);
    if (mode === "invalid") return response({ error: "invalid" }, 400);
    if (mode === "busy") return response({ error: "busy" }, 503);
    if (mode === "not_ready") return response({ error: "not_ready" }, 503);
    if (mode === "io") return response({ error: "io" }, 503);
    fixture.revision = "43";
    return response({ revision: "43", count: 0, committed: true, durable: true });
  } });
  const h = await editor(backend(), { handler: fixture.handler });
  await h.clickReset();
  h.typeReset("RESET");
  const ownerReads = () => h.calls.filter(call => call.route === "/config/owner").length;

  for (const [value, key] of [
    ["stale", /config_reset_failed_stale/],
    ["invalid", /config_reset_failed_invalid/],
    ["busy", /config_reset_failed_busy/],
    ["not_ready", /config_reset_failed_not_ready/],
    ["io", /config_reset_failed_io/],
  ]) {
    mode = value;
    const before = ownerReads();
    const posts = resetPosts(h).length;
    await h.clickResetConfirm();
    assert.equal(resetPosts(h).length, posts + 1, value + " sends exactly one attempt");
    assert.equal(ownerReads(), before, value + " never refreshes automatically");
    assert.match(h.resetText(), key);
    assert.doesNotMatch(h.resetText(), /config_reset_success/);
    assert.ok(h.resetDialog(), value + " keeps a consistent dialog");
    assert.equal(h.resetConfirm().disabled, false, value + " leaves an explicit retry possible");
  }

  mode = "stale";
  await h.clickResetConfirm();
  assert.equal(h.resetRefresh().hidden, false, "only a stale failure offers a revision refresh");
  const posts = resetPosts(h).length;
  assert.equal(h.resetExpected().textContent, "config_reset_expected_revision: 41");
  fixture.revision = "42";
  await h.resetRefresh().listeners.click();
  await tick();
  assert.equal(h.resetExpected().textContent, "config_reset_expected_revision: 42");
  assert.equal(h.resetRefresh().hidden, true);
  assert.equal(resetPosts(h).length, posts, "refresh is a GET and never replays the reset");
  mode = "ok";
  await h.clickResetConfirm();
  assert.deepEqual(resetPosts(h).at(-1).body,
    { expected_revision: "42", confirm: "RESET_IRRIGATION" });
  assert.match(h.resetText(), /config_reset_success: 43/);
  assert.doesNotMatch(h.resetText(), /config_reset_failed_/);
});

test("double-click on reset confirm is deduplicated and blocks import actions while pending", async () => {
  let release;
  const held = new Promise(resolve => { release = resolve; });
  const h = await editor(backend(), { handler: route => {
    if (route === "/config/owner") return response(resetOwner);
    if (route.startsWith("/config/owner/zones?")) return response({ available: true,
      revision: "41", offset: 0, total: 0, next_offset: null, zones: [] });
    if (route === "/config/owner/import/reset") return held;
    return null;
  } });
  await h.clickReset();
  h.typeReset("RESET");
  h.resetConfirm().listeners.click();
  h.resetConfirm().listeners.click();
  await tick();
  assert.equal(resetPosts(h).length, 1);
  assert.equal(h.resetConfirm().disabled, true);
  assert.equal(h.resetAction().disabled, true, "reset action stays disabled during reset");
  assert.equal(h.importValidate().disabled, true, "import review is blocked during reset");
  release(response({ revision: "42", count: 0, committed: true, durable: true }));
  await tick();
  await tick();
  assert.match(h.resetText(), /config_reset_success: 42/);
  assert.equal(h.resetAction().disabled, false);
  assert.equal(h.importValidate().disabled, false);
});

test("reset action is disabled while an import review or apply is in flight", async () => {
  let release;
  const held = new Promise(resolve => { release = resolve; });
  const h = await editor(backend(), { handler: route => {
    if (route === "/config/owner") return response(resetOwner);
    if (route.startsWith("/config/owner/zones?")) return response({ available: true,
      revision: "41", offset: 0, total: 0, next_offset: null, zones: [] });
    if (route === "/config/owner/import/validate") return held;
    return null;
  } });
  h.importArea().value = JSON.stringify(importDoc());
  const pending = h.clickImport();
  await tick();
  assert.equal(h.resetAction().disabled, true, "in-flight validation blocks reset");
  await h.clickReset();
  assert.equal(h.resetDialog(), undefined, "clicking the disabled action offers no dialog");
  release(response(importReply(importDiff())));
  await pending;
  assert.equal(h.resetAction().disabled, false);
  assert.equal(resetPosts(h).length, 0);
});

test("teardown aborts an in-flight reset and ignores its late success", async () => {
  let release;
  const held = new Promise(resolve => { release = resolve; });
  const h = await editor(backend(), { handler: route => {
    if (route === "/config/owner") return response(resetOwner);
    if (route.startsWith("/config/owner/zones?")) return response({ available: true,
      revision: "41", offset: 0, total: 0, next_offset: null, zones: [] });
    if (route === "/config/owner/import/reset") return held;
    return null;
  } });
  await h.clickReset();
  h.typeReset("RESET");
  h.resetConfirm().listeners.click();
  await tick();
  const posts = resetPosts(h);
  assert.equal(posts.length, 1);

  h.leave();
  assert.equal(posts[0].options.signal.aborted, true, "in-flight reset is aborted");
  assert.equal(h.resetDialog(), undefined);

  release(response({ revision: "42", count: 0, committed: true, durable: true }));
  await tick();
  await tick();
  assert.doesNotMatch(h.resetText(), /config_reset_success/);
  assert.doesNotMatch(h.resetText(), /config_reset_pending/);
  assert.equal(resetPosts(h).length, 1);
});
