const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');

function fixture(stored = null) {
  class Element {
    constructor(tag) { this.tagName = tag.toUpperCase(); this.children = []; this.events = {}; this.textContent = ''; }
    appendChild(child) { child.parentNode = this; this.children.push(child); return child; }
    setAttribute() {}
    addEventListener(name, fn) { this.events[name] = fn; }
    querySelector(tag) { return this.children.find(child => child.tagName === tag.toUpperCase()); }
    remove() { if (this.parentNode) this.parentNode.children = this.parentNode.children.filter(child => child !== this); }
    show() {}
    close() {}
    focus() {}
    set innerHTML(value) { this.children = []; }
  }
  const listeners = new Set(), calls = [], timers = [];
  const document = { hidden: false, createElement: tag => new Element(tag),
    addEventListener: () => {}, removeEventListener: () => {} };
  const context = { document, Uint8Array, BigInt, AbortController, crypto: { getRandomValues: bytes => bytes.fill(1) },
    localStorage: { getItem: () => stored, setItem: (key, value) => { stored = value; } },
    WATERING_INTENT: 'intent', readWateringIntent: raw => raw ? JSON.parse(raw) : null,
    wateringViewMatches: (view, intent) => view.authority === intent.authority && view.client_key === intent.body.idempotency_key &&
      view.zone_id === intent.body.zone_id && view.effective_revision === intent.body.expected_revision,
    safetyAbort: { generation: 0, pending: 0, listeners }, t: key => key,
    setTimeout: fn => { timers.push(fn); return timers.length; }, clearTimeout: () => {},
    getJson: async path => { calls.push(path); return { identity: 'a'.repeat(32) }; },
    postJson: async (path, body) => { calls.push(path); throw new Error('lost'); } };
  vm.createContext(context);
  vm.runInContext(fs.readFileSync('webui/js/sections/control.js', 'utf8'), context);
  const root = new Element('div');
  context.renderOwnerIrg(root, [{ id: '1', plant_count: 1 }],
    { state: 'eligible', dose: '1', basis: 0, runtime: '1', ceiling: '1', enabled: 1 }, { revision: '2' });
  const all = node => [node, ...node.children.flatMap(all)];
  return { root, context, calls, timers, all: () => all(root), stored: () => stored };
}

test('STOP invalidates manual confirmation and Tab is not trapped', async () => {
  const f = fixture();
  f.all().find(n => n.textContent === 'control_irg_start').events.click();
  const dialog = f.all().find(n => n.tagName === 'DIALOG');
  let prevented = false;
  dialog.events.keydown({ key: 'Tab', preventDefault: () => { prevented = true; } });
  assert.equal(prevented, false);
  const confirm = f.all().find(n => n.textContent === 'control_irg_confirm_start');
  f.context.safetyAbort.generation++; f.context.safetyAbort.pending++;
  for (const listener of f.context.safetyAbort.listeners) listener();
  await confirm.events.click();
  assert.equal(f.stored(), null);
  assert.deepEqual(f.calls, []);
});

test('lost start persists its authority and exact body before dispatch', async () => {
  const f = fixture();
  f.all().find(n => n.textContent === 'control_irg_start').events.click();
  await f.all().find(n => n.textContent === 'control_irg_confirm_start').events.click();
  const intent = JSON.parse(f.stored());
  assert.equal(intent.authority, 'a'.repeat(32));
  assert.equal(intent.body.zone_id, '1');
  assert.equal(intent.ambiguous, true);
  assert.deepEqual(f.calls, ['/operations/authority', '/operations/authority', '/operations/start']);
});
