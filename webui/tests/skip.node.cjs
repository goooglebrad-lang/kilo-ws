const { test } = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");

test("skip link targets the visible route without navigation or controller actions", async () => {
  const names = ["dashboard", "control", "watering", "diagnostics", "configuration",
    "maintenance", "history", "logs", "system-checks", "updates"];
  const elements = {};
  let focused = null;
  for (const id of [...names, ...names.map(name => "h-" + name), "skip-link", "safety-controls", "footer-ts", "header-date", "header-time"]) {
    elements[id] = { id, hidden: false, attributes: {}, setAttribute(k, v) { this.attributes[k] = v; },
      addEventListener(k, fn) { this[k] = fn; }, focus() { focused = this.id; } };
  }
  const listeners = {};
  const calls = [];
  const requests = [];
  let rejectStatus;
  const statusRequest = new Promise((resolve, reject) => { rejectStatus = reject; });
  const noop = () => {};
  const context = vm.createContext({
    document: { documentElement: { lang: "en" }, getElementById: id => elements[id], querySelectorAll: () => [], addEventListener: noop },
    window: { location: { hash: "#dashboard" }, addEventListener: (type, fn) => { listeners[type] = fn; } },
    subscribe: noop, renderSafetyControls: noop, renderHeader: noop, connectSSE: noop, invalidateDashboardBudget: noop,
    statusClockNow: () => null, setInterval: noop, performance: { now: () => 0 },
    statusRevision: 0, statusRequestSequence: 0,
    getJson: url => { requests.push(url); return statusRequest; },
    diagnosticsChecksContext: null, diagnosticsChecksFocus: null,
    leaveControl: noop, leaveHistory: noop, leaveDiagnostics: noop, leaveSystemChecks: noop, leaveWatering: noop,
    ...Object.fromEntries(names.map(name => ["load" + name.split("-").map(s => s[0].toUpperCase() + s.slice(1)).join(""), () => calls.push(name)])),
  });
  for (const file of ["i18n.js", "app.js"]) {
    vm.runInContext(fs.readFileSync(path.join(__dirname, "..", "js", file), "utf8"), context);
  }
  assert.deepEqual(requests, ["/status"]);
  assert.equal(context.statusRequestSequence, 1);
  assert.equal(elements["footer-ts"].textContent, "--/--/-- --:--");
  elements["footer-ts"].textContent = "awaiting status";
  rejectStatus(new Error("offline"));
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(elements["footer-ts"].textContent, "--/--/-- --:--", "status refresh completed");
  const link = elements["skip-link"];
  assert.equal(link.textContent, "Skip to main content");
  assert.equal(link.lang, "en");
  for (const [hash, expected] of [["#dashboard", "dashboard"], ["#watering", "watering"], ["#history", "history"], ["#invalid", "dashboard"], ["#toString", "dashboard"]]) {
    context.window.location.hash = hash;
    listeners.hashchange();
    assert.equal(link.attributes.href, "#" + expected);
    assert.equal(elements[expected].hidden, false);
    assert.equal(elements["h-" + expected].attributes.tabindex, "-1");
    const before = calls.length;
    let prevented = false;
    focused = null;
    link.click({ button: 0, preventDefault() { prevented = true; } });
    assert.equal(focused, "h-" + expected);
    assert.equal(prevented, true);
    assert.equal(context.window.location.hash, hash);
    assert.equal(calls.length, before);
    context.window.location.hash = link.attributes.href;
    listeners.hashchange();
    assert.equal(elements[expected].hidden, false, "copied href must resolve to the same section");
    let modifiedPrevented = false;
    focused = null;
    link.click({ button: 0, ctrlKey: true, preventDefault() { modifiedPrevented = true; } });
    assert.equal(modifiedPrevented, false);
    assert.equal(focused, null);
  }
  vm.runInContext('setLocale("ru")', context);
  assert.equal(link.textContent, "Перейти к основному содержимому");
  assert.equal(link.lang, "ru");
  assert.equal(context.document.documentElement.lang, "en");
  vm.runInContext('setLocale("toString")', context);
  assert.equal(link.lang, "ru");
  assert.equal(context.document.documentElement.lang, "en");
  vm.runInContext('setLocale("en")', context);
  assert.equal(context.document.documentElement.lang, "en");
  assert.equal(link.lang, "en");
  assert.equal(link.textContent, "Skip to main content");
  assert.deepEqual(requests, ["/status"]);
});
