const { test } = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");

function fixture() {
  class Target {
    constructor() { this.listeners = new Map(); }
    addEventListener(type, fn) { if (!this.listeners.has(type)) this.listeners.set(type, new Set()); this.listeners.get(type).add(fn); }
    removeEventListener(type, fn) { this.listeners.get(type)?.delete(fn); }
    emit(type, event) { for (const fn of [...(this.listeners.get(type) || [])]) fn(event); }
    count() { return [...this.listeners.values()].reduce((n, set) => n + set.size, 0); }
  }
  class Element extends Target {
    constructor() { super(); this.attrs = {}; this.style = {}; this.isConnected = false; this.offsetWidth = 100; this.offsetHeight = 40; }
    setAttribute(k, v) { this.attrs[k] = v; }
    getAttribute(k) { return this.attrs[k] ?? null; }
    removeAttribute(k) { delete this.attrs[k]; }
    contains(target) { return target === this; }
    getBoundingClientRect() { return { left: 190, bottom: 190 }; }
    insertAdjacentElement(_where, el) { el.isConnected = this.isConnected; }
    remove() { this.isConnected = false; }
  }
  const document = new Target();
  document.createElement = () => new Element();
  document.body = { appendChild(el) { el.isConnected = true; } };
  const window = new Target();
  window.innerWidth = 200; window.innerHeight = 200;
  const observers = [];
  class MutationObserver {
    constructor(fn) { this.fn = fn; this.active = false; observers.push(this); }
    observe() { this.active = true; }
    disconnect() { this.active = false; }
  }
  const ctx = vm.createContext({ document, window, MutationObserver, t: x => x });
  vm.runInContext(fs.readFileSync(path.join(__dirname, "..", "js/components/help-popover.js"), "utf8"), ctx);
  const trigger = () => { const el = new Element(); el.isConnected = true; ctx.attachHelp(el, "Help"); return el; };
  const click = el => { el.emit("click", { target: el }); document.emit("click", { target: el }); };
  const active = () => vm.runInContext("activeHelp", ctx);
  return { document, window, observers, ctx, trigger, click, active };
}

test("replacement, toggle, click-away and Escape clean up without stealing focus", () => {
  const f = fixture();
  const a = f.trigger(), b = f.trigger();
  a.setAttribute("aria-describedby", "existing");
  f.click(a);
  const first = f.active();
  assert.equal(a.getAttribute("aria-describedby"), "existing " + first.pop.id);
  f.click(b);
  assert.equal(a.getAttribute("aria-describedby"), "existing");
  assert.equal(first.observer.active, false);
  assert.equal(f.document.count(), 2);
  let prevented = false;
  f.document.emit("keydown", { key: "Escape", preventDefault() { prevented = true; } });
  assert.equal(prevented, false);
  assert.equal(f.active(), null);
  assert.equal(f.document.count(), 0);
  assert.equal(f.window.count(), 0);
  f.click(a); f.click(a);
  assert.equal(f.active(), null);
  f.click(b);
  const stop = {};
  f.document.emit("click", { target: stop });
  assert.equal(f.active(), null);
  assert.equal(f.document.count(), 0);
});

test("detachment, focus departure and explicit route disposal disconnect everything", () => {
  const f = fixture();
  const a = f.trigger();
  f.click(a);
  a.isConnected = false;
  f.observers.at(-1).fn();
  assert.equal(f.active(), null);
  assert.equal(f.document.count(), 0);
  f.click(a);
  assert.equal(f.active(), null);
  a.isConnected = true;
  f.click(a);
  a.emit("focusout", {});
  assert.equal(f.active(), null);
  f.click(a);
  f.ctx.closeHelpPopover();
  assert.equal(f.document.count(), 0);
  assert.equal(f.window.count(), 0);
  assert.ok(f.observers.every(o => !o.active));
});

test("locale refresh closes open help and relabels mounted buttons without retaining them", () => {
  const f = fixture();
  const a = f.trigger();
  a.setAttribute("data-help-label-key", "line");
  a.setAttribute("data-help-label-suffix", " #1");
  f.document.querySelectorAll = () => [a];
  f.click(a);
  f.ctx.refreshHelpLocale();
  assert.equal(a.getAttribute("aria-label"), "line #1");
  assert.equal(a.getAttribute("aria-describedby"), null);
  assert.equal(f.active(), null);
  assert.equal(f.document.count(), 0);
  assert.ok(f.observers.every(o => !o.active));
  f.document.querySelectorAll = () => [];
  f.ctx.refreshHelpLocale();
  assert.equal(f.document.count(), 0);
});
