const { test } = require("node:test");
const assert = require("node:assert/strict");
const vm = require("node:vm");
const fs = require("node:fs");
const path = require("node:path");

class Element {
  constructor(tag) { this.tag = tag; this.children = []; this.listeners = {}; this.text = ""; this.hidden = false; }
  appendChild(child) { this.children.push(child); return child; }
  set innerHTML(value) { this.text = value; this.children = []; }
  set textContent(value) { this.text = String(value); this.children = []; }
  get textContent() { return [this.text, ...this.children.map(child => child.textContent)].join(" "); }
  setAttribute(name, value) { this[name] = value; }
  addEventListener(name, fn) { this.listeners[name] = fn; }
  removeEventListener(name, fn) { if (this.listeners[name] === fn) delete this.listeners[name]; }
  querySelectorAll(tag) { return this.children.flatMap(child => [...(child.tag === tag ? [child] : []), ...child.querySelectorAll(tag)]); }
}

function harness() {
  const el = new Element("main"), section = new Element("section");
  const requests = [], timers = new Map(), windowListeners = {}, documentListeners = {};
  let timerId = 0;
  let fresh = true;
  const subscribers = new Set();
  const listen = map => ({ addEventListener: (key, fn) => { map[key] = fn; },
    removeEventListener: (key, fn) => { if (map[key] === fn) delete map[key]; } });
  const context = vm.createContext({ AbortController,
    document: { hidden: false, getElementById: id => id === "logs" ? section : el,
      createElement: tag => new Element(tag), ...listen(documentListeners) },
    window: { location: { hash: "#logs" }, ...listen(windowListeners) },
    t: key => key,
    snapshotFresh: () => fresh,
    subscribe: fn => { subscribers.add(fn); return () => subscribers.delete(fn); },
    setTimeout: fn => { timers.set(++timerId, fn); return timerId; }, clearTimeout: id => timers.delete(id),
    getJson: (url, options) => new Promise((resolve, reject) => requests.push({ url, options, resolve, reject })),
  });
  for (const file of ["components/log-list.js", "sections/logs.js"]) vm.runInContext(
    fs.readFileSync(path.join(__dirname, "..", "js", file), "utf8"), context, { filename: file });
  const flush = async () => { for (let i = 0; i < 20; i++) await Promise.resolve(); };
  const more = () => el.querySelectorAll("button").find(button => button.textContent === "log_show_more");
  const load = () => context.loadLogs();
  const page = async (entries, next_cursor) => {
    const pending = more().listeners.click(); requests.at(-1).resolve({ entries, next_cursor }); await pending;
  };
  const setFresh = value => { fresh = value; for (const fn of [...subscribers]) fn(); };
  return { context, el, section, requests, timers, windowListeners, documentListeners, load, flush, more, page, setFresh, subscribers };
}
const sample = channel => ({ channel, value: 1 });

test("History Operations handoff is a native scope-preserving hash link in both views", async () => {
  const h = harness(), initial = h.load();
  h.requests[0].resolve({ entries: [], next_cursor: null }); await initial;
  for (const view of ["samples", "events"]) {
    if (view === "events") await openEvents(h, eventPage([]));
    const links = h.el.querySelectorAll("a");
    assert.equal(links.length, 1);
    assert.equal(links[0].href, "#history");
    assert.equal(links[0].textContent, "log_history_operations");
  }
});

test("Logs retains its selector and exposes only API-supported scalar channels", async () => {
  const h = harness(), initial = h.load();
  assert.equal(h.requests[0].url, "/history/logs?channel=any&limit=20");
  h.requests[0].resolve({ entries: [sample("event")], next_cursor: null }); await initial;
  const picker = h.el.querySelectorAll("select")[0];
  assert.deepEqual(picker.children.map(option => option.value), ["any", "telemetry", "event", "checkrun", "watering"]);
  picker.value = "event"; picker.listeners.change();
  assert.equal(h.requests[1].url, "/history/logs?channel=event&limit=20");
  h.requests[1].resolve({ entries: [], next_cursor: null }); await h.flush();
  assert.equal(h.el.querySelectorAll("select").length, 1);
  assert.match(h.el.textContent, /log_no_entries/);
});

test("failed and malformed first pages are unavailable, not empty history", async () => {
  for (const response of [new Error("offline"), null, {}, { entries: null, next_cursor: null },
    { entries: [null], next_cursor: null }, { entries: [], next_cursor: "20" },
    { entries: [], next_cursor: -1 }, { entries: [], next_cursor: 0 },
    { entries: [], next_cursor: 0x100000000 }, { entries: Array(21).fill(sample("event")), next_cursor: null }]) {
    const h = harness(), pending = h.load();
    if (response instanceof Error) h.requests[0].reject(response); else h.requests[0].resolve(response);
    await pending;
    assert.match(h.el.textContent, /status_unavailable/);
    assert.doesNotMatch(h.el.textContent, /log_no_entries/);
    assert.equal(h.timers.size, 0);
  }
});

test("Logs paging is single-flight, preserves evidence on failure, and retries the same cursor", async () => {
  const h = harness(), pending = h.load();
  h.requests[0].resolve({ entries: [sample("watering")], next_cursor: 20 }); await pending;
  const oldMore = h.more(), first = oldMore.listeners.click();
  oldMore.listeners.click(); h.more().listeners.click();
  assert.equal(h.requests.length, 2);
  assert.equal(h.more().disabled, true);
  h.requests[1].reject(new Error("offline")); await first;
  assert.match(h.el.textContent, /watering/); assert.match(h.el.textContent, /status_unavailable/);
  assert.doesNotMatch(h.el.textContent, /log_no_entries/);
  const retry = h.more().listeners.click();
  assert.equal(h.requests[2].url, h.requests[1].url);
  h.requests[2].resolve({ entries: [sample("event")], next_cursor: 20 }); await retry;
  assert.match(h.el.textContent, /status_unavailable/);
  await h.page([sample("telemetry")], null);
  assert.match(h.el.textContent, /telemetry/); assert.doesNotMatch(h.el.textContent, /status_unavailable/);
  assert.equal(h.more(), undefined);
});

test("Logs caps retained rows and removes paging when the bound is reached", async () => {
  const h = harness(), pending = h.load();
  h.requests[0].resolve({ entries: Array(20).fill(sample("event")), next_cursor: 20 }); await pending;
  for (let page = 2; page <= 10; page++) await h.page(Array(20).fill(sample("event")), page * 20);
  assert.equal(h.el.querySelectorAll("tbody")[0].children.length, 200);
  assert.equal(h.more(), undefined);
  assert.match(h.el.textContent, /limit: 10 pages \/ 200 samples/);
});

test("sparse pages cannot bypass the page bound", async () => {
  const h = harness(), pending = h.load();
  h.requests[0].resolve({ entries: [], next_cursor: 20 }); await pending;
  for (let page = 2; page <= 10; page++) await h.page([], page * 20);
  assert.equal(h.more(), undefined);
  assert.match(h.el.textContent, /limit: 10 pages \/ 200 samples/);
  assert.equal(h.requests.length, 10);
});

test("reload aborts older reads and late replies cannot overwrite a new generation", async () => {
  for (const fail of [true, false]) {
    const h = harness(), old = h.load(), latest = h.load();
    assert.equal(h.requests[0].options.signal.aborted, true);
    h.requests[1].resolve({ entries: [sample("new-evidence")], next_cursor: null }); await latest;
    if (fail) h.requests[0].reject(new Error("late"));
    else h.requests[0].resolve({ entries: [sample("old-evidence")], next_cursor: null });
    await old; await h.flush();
    assert.match(h.el.textContent, /new-evidence/);
    assert.doesNotMatch(h.el.textContent, /old-evidence|status_unavailable/);
  }
});

test("timeout bounds stalled reads even when the transport ignores abort", async () => {
  const h = harness(), pending = h.load();
  [...h.timers.values()][0](); await pending;
  assert.equal(h.requests[0].options.signal.aborted, true);
  assert.match(h.el.textContent, /status_unavailable/);
  assert.equal(h.el.querySelectorAll("button")[0].disabled, false);
  h.requests[0].resolve({ entries: [sample("late")], next_cursor: null }); await h.flush();
  assert.doesNotMatch(h.el.textContent, /late|log_no_entries/);
});

test("route departure cancels reads, removes lifecycle listeners and blocks retained controls", async () => {
  const h = harness(), pending = h.load();
  const picker = h.el.querySelectorAll("select")[0];
  const retainedChange = picker.listeners.change;
  h.context.window.location.hash = "#diagnostics"; h.section.hidden = true;
  h.windowListeners.hashchange(); await pending;
  assert.equal(h.requests[0].options.signal.aborted, true);
  assert.equal(h.timers.size, 0);
  assert.deepEqual(Object.keys(h.windowListeners), []);
  assert.deepEqual(Object.keys(h.documentListeners), []);
  picker.value = "event"; retainedChange();
  h.requests[0].resolve({ entries: [sample("late")], next_cursor: null }); await h.flush();
  assert.equal(h.requests.length, 1); assert.doesNotMatch(h.el.textContent, /late|log_no_entries/);
});

test("hiding the page aborts pending paging and permits explicit refresh on return", async () => {
  const h = harness(), pending = h.load();
  h.requests[0].resolve({ entries: [sample("event")], next_cursor: 20 }); await pending;
  const paging = h.more().listeners.click();
  h.context.document.hidden = true; h.documentListeners.visibilitychange(); await paging;
  assert.equal(h.requests[1].options.signal.aborted, true);
  h.context.document.hidden = false; h.documentListeners.visibilitychange();
  assert.match(h.el.textContent, /log_stale/);
  h.el.querySelectorAll("button")[0].listeners.click();
  h.requests[2].resolve({ entries: [], next_cursor: null }); await h.flush();
  assert.match(h.el.textContent, /log_no_entries/);
  assert.doesNotMatch(h.el.textContent, /log_stale/);
});

const eventEntry = overrides => Object.assign({
  event_id: "1", event_type: "fault_raised", severity: "critical",
  source: "pc", serial: "7", code: "E1", time_us: "100",
  time_basis: "owner_monotonic_us_not_utc",
}, overrides);
const wcEvent = overrides => {
  const event = eventEntry(Object.assign({ source: "wc" }, overrides));
  delete event.serial;
  return event;
};
const eventPage = (entries, next_cursor = null, extra = {}) => Object.assign({
  entries, next_cursor, retained: entries.length, truncated: false, complete: false,
}, extra);
const viewButton = (h, view) => h.el.querySelectorAll("button")
  .find(button => button.textContent === "log_view_" + view);
const switchView = (h, view) => viewButton(h, view).listeners.click();
const openEvents = async (h, page) => {
  const pending = switchView(h, "events");
  h.requests.at(-1).resolve(page);
  await pending;
};

for (const view of ["samples", "events"]) {
  test(`${view} BFCache suspension retains rows, aborts pages and resumes only for deliberate refresh`, async () => {
    const h = harness(), initial = h.load();
    h.requests[0].resolve({ entries: [sample("kept")], next_cursor: 20 }); await initial;
    if (view === "events") await openEvents(h, eventPage([eventEntry({ event_id: "5", code: "kept" })], "5"));
    const paging = h.more().listeners.click(), request = h.requests.at(-1);
    h.windowListeners.pagehide({ persisted: true });
    assert.equal(request.options.signal.aborted, true);
    assert.equal(h.more().disabled, true);
    await paging;
    h.setFresh(false);
    h.windowListeners.pageshow({ persisted: true });
    h.windowListeners.pageshow({ persisted: true });
    assert.equal(h.subscribers.size, 1);
    assert.match(h.el.textContent, /kept/);
    assert.match(h.el.textContent, /log_stale/);
    assert.equal(h.el.querySelectorAll("button")[0].disabled, true);
    h.setFresh(true);
    assert.equal(h.more().disabled, true);
    const count = h.requests.length;
    request.resolve(view === "events" ? eventPage([eventEntry({ event_id: "4", code: "late" })]) :
      { entries: [sample("late")], next_cursor: null });
    await h.flush();
    assert.doesNotMatch(h.el.textContent, /late/);
    assert.equal(h.requests.length, count);
    const refresh = h.el.querySelectorAll("button")[0].listeners.click();
    h.requests.at(-1).resolve(view === "events" ? eventPage([eventEntry({ code: "fresh" })]) :
      { entries: [sample("fresh")], next_cursor: null });
    await refresh;
    assert.match(h.el.textContent, /fresh/);
    assert.doesNotMatch(h.el.textContent, /log_stale/);
    h.windowListeners.pagehide({ persisted: false });
    assert.equal(h.subscribers.size, 0);
    assert.deepEqual(Object.keys(h.windowListeners), []);
    assert.deepEqual(Object.keys(h.documentListeners), []);
  });

  test(`${view} failed refresh marks previously fresh rows stale until successful refresh`, async () => {
    const h = harness(), initial = h.load();
    h.requests[0].resolve({ entries: [sample("kept")], next_cursor: 20 }); await initial;
    if (view === "events") await openEvents(h, eventPage([eventEntry({ event_id: "5", code: "kept" })], "5"));
    const refresh = () => h.el.querySelectorAll("button")[0].listeners.click();
    let pending = refresh();
    h.requests.at(-1).reject(new Error("failed")); await pending;
    assert.match(h.el.textContent, /kept/);
    assert.match(h.el.textContent, /log_stale/);
    assert.equal(h.more().disabled, true);
    const count = h.requests.length;
    h.more().listeners.click();
    assert.equal(h.requests.length, count);
    pending = refresh();
    h.requests.at(-1).resolve(view === "events" ? eventPage([eventEntry({ event_id: "6", code: "fresh" })], "6") :
      { entries: [sample("fresh")], next_cursor: 20 });
    await pending;
    assert.doesNotMatch(h.el.textContent, /log_stale|kept/);
    assert.equal(h.more().disabled, false);
  });

  test(`${view} retains stale rows and fences a page across disconnect and reconnect`, async () => {
    const h = harness(), initial = h.load();
    h.requests[0].resolve({ entries: [sample("kept")], next_cursor: 20 }); await initial;
    if (view === "events") await openEvents(h, eventPage([eventEntry({ event_id: "5", code: "kept" })], "5"));
    const more = h.more(), paging = more.listeners.click(), request = h.requests.at(-1);
    h.setFresh(false);
    assert.equal(request.options.signal.aborted, true);
    await paging;
    assert.match(h.el.textContent, /kept/);
    assert.match(h.el.textContent, /log_stale/);
    assert.equal(h.more().disabled, true);
    assert.equal(h.el.querySelectorAll("button")[0].disabled, true);
    h.setFresh(true);
    assert.equal(h.more().disabled, true);
    assert.equal(h.el.querySelectorAll("button")[0].disabled, false);
    const count = h.requests.length;
    more.listeners.click();
    assert.equal(h.requests.length, count);
    request.resolve(view === "events" ? eventPage([eventEntry({ event_id: "4", code: "late" })]) :
      { entries: [sample("late")], next_cursor: null });
    await h.flush();
    assert.doesNotMatch(h.el.textContent, /late/);
    let refresh = h.el.querySelectorAll("button")[0].listeners.click();
    assert.equal(h.requests.length, count + 1);
    h.requests.at(-1).reject(new Error("unavailable"));
    await refresh;
    assert.match(h.el.textContent, /kept/);
    assert.match(h.el.textContent, /log_stale/);
    refresh = h.el.querySelectorAll("button")[0].listeners.click();
    h.requests.at(-1).resolve(view === "events" ? eventPage([eventEntry({ code: "fresh" })]) :
      { entries: [sample("fresh")], next_cursor: null });
    await refresh;
    assert.match(h.el.textContent, /fresh/);
    assert.doesNotMatch(h.el.textContent, /log_stale|kept/);
    h.context.leaveLogs();
    assert.equal(h.subscribers.size, 0);
  });
}

test("BFCache restore after route departure disposes Logs and ignores old controls", async () => {
  const h = harness(), pending = h.load();
  const refresh = h.el.querySelectorAll("button")[0].listeners.click;
  h.windowListeners.pagehide({ persisted: true });
  h.context.window.location.hash = "#history";
  h.windowListeners.pageshow({ persisted: true });
  await pending;
  assert.equal(h.subscribers.size, 0);
  assert.deepEqual(Object.keys(h.windowListeners), []);
  refresh();
  h.requests[0].resolve({ entries: [sample("late")], next_cursor: null });
  await h.flush();
  assert.equal(h.requests.length, 1);
  assert.doesNotMatch(h.el.textContent, /late/);
});

test("canonical event pages reject unseen IDs at or above the wide cursor including terminal pages", async () => {
  const h = harness(), initial = h.load();
  h.requests[0].resolve({ entries: [], next_cursor: null }); await initial;
  await openEvents(h, eventPage([eventEntry({ event_id: "18446744073709551614", code: "kept" })], "18446744073709551614"));
  for (const [ids, next] of [
    [["18446744073709551615", "18446744073709551613"], "18446744073709551613"],
    [["18446744073709551615"], null],
    [["18446744073709551614"], null],
  ]) {
    const pending = h.more().listeners.click();
    h.requests.at(-1).resolve(eventPage(ids.map(event_id => eventEntry({ event_id, code: "invalid" })), next));
    await pending;
    assert.match(h.el.textContent, /log_events_error_malformed/);
    assert.doesNotMatch(h.el.textContent, /invalid/);
    assert.match(h.el.textContent, /kept/);
  }
  const pending = h.more().listeners.click();
  h.requests.at(-1).resolve(eventPage([eventEntry({ event_id: "18446744073709551613", code: "valid" })]));
  await pending;
  assert.match(h.el.textContent, /valid/);
});

test("canonical events load and page through next_cursor without gaps", async () => {
  const h = harness(), first = h.load();
  h.requests[0].resolve({ entries: [sample("event")], next_cursor: null }); await first;
  await openEvents(h, eventPage([
    eventEntry({ event_id: "5", code: "newest" }),
    eventEntry({ event_id: "4", code: "older" }),
  ], "4", { retained: 5 }));
  assert.match(h.el.textContent, /log_events_title/);
  assert.match(h.el.textContent, /newest|older/);
  assert.match(h.el.textContent, /log_events_time_basis_note/);
  assert.match(h.el.textContent, /log_events_loaded_count: 2/);
  const paging = h.more().listeners.click();
  assert.equal(h.requests.at(-1).url, "/history/events?limit=20&cursor=4");
  h.requests.at(-1).resolve(eventPage([
    eventEntry({ event_id: "3", code: "oldest" }),
  ], null, { retained: 5 }));
  await paging;
  assert.equal(h.el.querySelectorAll("tbody")[0].children.length, 3);
  assert.match(h.el.textContent, /log_events_loaded_count: 3/);
  assert.match(h.el.textContent, /oldest/);
  assert.equal(h.more(), undefined);
  assert.doesNotMatch(h.el.textContent, /log_events_error/);
});

test("canonical events failures are typed and never presented as empty success", async () => {
  const cases = [
    [Object.assign(new Error("bad query"), { status: 400 }), /log_events_error_bad_request/],
    [Object.assign(new Error("not ready"), { status: 503 }), /log_events_error_unavailable/],
    [new Error("offline"), /log_events_error_unavailable/],
    [eventPage([eventEntry()], null, { complete: true }), /log_events_error_malformed/],
  ];
  for (const [response, message] of cases) {
    const h = harness(), first = h.load();
    h.requests[0].resolve({ entries: [sample("event")], next_cursor: null }); await first;
    const pending = switchView(h, "events");
    assert.match(h.el.textContent, /log_events_loading/);
    assert.doesNotMatch(h.el.textContent, /log_events_loaded_count/);
    if (response instanceof Error) h.requests.at(-1).reject(response);
    else h.requests.at(-1).resolve(response);
    await pending;
    assert.match(h.el.textContent, message);
    assert.doesNotMatch(h.el.textContent, /log_events_loading|log_events_loaded_count/);
    assert.doesNotMatch(h.el.textContent, /log_events_empty/);
    assert.equal(h.el.querySelectorAll("tbody").length, 0);
  }
});

test("canonical events paging failures preserve the prior page and retry the same cursor", async () => {
  const h = harness(), first = h.load();
  h.requests[0].resolve({ entries: [sample("event")], next_cursor: null }); await first;
  await openEvents(h, eventPage([eventEntry({ event_id: "3", code: "kept" })], "3"));
  const failures = [
    Object.assign(new Error("bad query"), { status: 400 }),
    Object.assign(new Error("not ready"), { status: 503 }),
    eventPage([eventEntry({ event_id: "2" })], null, { complete: true }),
  ];
  const messages = [/log_events_error_bad_request/, /log_events_error_unavailable/,
    /log_events_error_malformed/];
  for (let index = 0; index < failures.length; index++) {
    const paging = h.more().listeners.click();
    const url = h.requests.at(-1).url;
    if (failures[index] instanceof Error) h.requests.at(-1).reject(failures[index]);
    else h.requests.at(-1).resolve(failures[index]);
    await paging;
    assert.match(h.el.textContent, messages[index]);
    assert.match(h.el.textContent, /kept/);
    assert.match(h.el.textContent, /log_events_loaded_count: 1/);
    assert.equal(h.el.querySelectorAll("tbody")[0].children.length, 1);
    assert.ok(h.more());
    assert.equal(h.requests.at(-1).url, url);
  }
  const retry = h.more().listeners.click();
  h.requests.at(-1).resolve(eventPage([eventEntry({ event_id: "2", code: "newest" })], null));
  await retry;
  assert.equal(h.el.querySelectorAll("tbody")[0].children.length, 2);
  assert.match(h.el.textContent, /log_events_loaded_count: 2/);
  assert.match(h.el.textContent, /newest/);
  assert.doesNotMatch(h.el.textContent, /log_events_error/);
});

test("canonical events reject duplicate and non-advancing pages without appending", async () => {
  const h = harness(), first = h.load();
  h.requests[0].resolve({ entries: [sample("event")], next_cursor: null }); await first;
  await openEvents(h, eventPage([
    eventEntry({ event_id: "5" }), eventEntry({ event_id: "4" }),
  ], "4"));
  let paging = h.more().listeners.click();
  h.requests.at(-1).resolve(eventPage([eventEntry({ event_id: "4" })], null)); await paging;
  assert.match(h.el.textContent, /log_events_error_malformed/);
  assert.equal(h.el.querySelectorAll("tbody")[0].children.length, 2);
  paging = h.more().listeners.click();
  h.requests.at(-1).resolve(eventPage([eventEntry({ event_id: "3" })], "4")); await paging;
  assert.match(h.el.textContent, /log_events_error_malformed/);
  assert.equal(h.el.querySelectorAll("tbody")[0].children.length, 2);
  paging = h.more().listeners.click();
  h.requests.at(-1).resolve(eventPage([eventEntry({ event_id: "3" })], null)); await paging;
  assert.equal(h.el.querySelectorAll("tbody")[0].children.length, 3);
  assert.doesNotMatch(h.el.textContent, /log_events_error/);
});

test("canonical events distinguish truncation, completeness and an empty retained set", async () => {
  const h = harness(), first = h.load();
  h.requests[0].resolve({ entries: [sample("event")], next_cursor: null }); await first;
  await openEvents(h, eventPage([eventEntry({ event_id: "9" })], null,
    { retained: 40, truncated: true }));
  assert.match(h.el.textContent, /log_events_retained: 40/);
  assert.match(h.el.textContent, /log_events_truncated: true/);
  assert.match(h.el.textContent, /log_events_complete: false/);
  assert.doesNotMatch(h.el.textContent, /log_events_empty/);
  const empty = harness(), emptyFirst = empty.load();
  empty.requests[0].resolve({ entries: [sample("event")], next_cursor: null }); await emptyFirst;
  await openEvents(empty, eventPage([], null, { retained: 0 }));
  assert.match(empty.el.textContent, /log_events_empty/);
  assert.match(empty.el.textContent, /log_events_loaded_count: 0/);
  assert.match(empty.el.textContent, /log_events_retained: 0/);
  assert.match(empty.el.textContent, /log_events_truncated: false/);
  assert.match(empty.el.textContent, /log_events_complete: false/);
  assert.doesNotMatch(empty.el.textContent, /log_events_error/);
  const retained = harness(), retainedFirst = retained.load();
  retained.requests[0].resolve({ entries: [], next_cursor: null }); await retainedFirst;
  await openEvents(retained, eventPage([], null, { retained: 7 }));
  assert.match(retained.el.textContent, /log_events_empty/);
  assert.match(retained.el.textContent, /log_events_loaded_count: 0/);
  assert.match(retained.el.textContent, /log_events_retained: 7/);
  assert.doesNotMatch(retained.el.textContent, /log_events_error/);
});

test("canonical events show WC without a serial and keep acknowledged faults visible", async () => {
  const h = harness(), first = h.load();
  h.requests[0].resolve({ entries: [sample("event")], next_cursor: null }); await first;
  await openEvents(h, eventPage([
    eventEntry({ event_id: "3", event_type: "fault_acknowledged", severity: "info", code: "ack" }),
    eventEntry({ event_id: "2", event_type: "fault_raised", severity: "critical", code: "raised" }),
    wcEvent({ event_id: "1", event_type: "fault_raised", severity: "unknown", code: "rs485",
      time_us: "50" }),
  ], null));
  const rows = h.el.querySelectorAll("tbody")[0].children;
  assert.equal(rows.length, 3);
  assert.equal(rows[0].children[1].textContent, "fault_acknowledged");
  assert.equal(rows[0].children[2].textContent, "info");
  assert.equal(rows[1].children[1].textContent, "fault_raised");
  assert.equal(rows[1].children[2].textContent, "critical");
  assert.equal(rows[2].children[2].textContent, "unknown");
  assert.equal(rows[2].children[3].textContent, "wc");
  assert.equal(rows[2].children[4].textContent, "\u2014");
  assert.equal(rows[0].children[4].textContent, "7");
  assert.equal(rows[2].children[7].textContent, "50");
  assert.equal(rows[2].children[8].textContent, "owner_monotonic_us_not_utc");
  assert.match(h.el.textContent, /fault_acknowledged/);
  assert.match(h.el.textContent, /fault_raised/);
});

test("Logs separates scalar samples from canonical events", async () => {
  const h = harness(), first = h.load();
  assert.equal(h.requests[0].url, "/history/logs?channel=any&limit=20");
  h.requests[0].resolve({ entries: [sample("event")], next_cursor: null }); await first;
  assert.match(h.el.textContent, /log_samples_notice/);
  assert.match(h.el.textContent, /log_title/);
  assert.doesNotMatch(h.el.textContent, /log_events_title/);
  assert.doesNotMatch(h.el.textContent, /log_events_loaded_count/);
  assert.equal(h.el.querySelectorAll("select").length, 1);
  const switching = switchView(h, "events");
  assert.equal(h.requests[1].url, "/history/events?limit=20");
  h.requests[1].resolve(eventPage([eventEntry({ event_id: "1" })], null)); await switching;
  assert.match(h.el.textContent, /log_events_title/);
  assert.match(h.el.textContent, /log_events_notice/);
  assert.doesNotMatch(h.el.textContent, /log_samples_notice/);
  assert.equal(h.el.querySelectorAll("select").length, 0);
  const back = switchView(h, "samples");
  assert.equal(h.requests.at(-1).url, "/history/logs?channel=any&limit=20");
  h.requests.at(-1).resolve({ entries: [], next_cursor: null }); await back;
  assert.match(h.el.textContent, /log_samples_notice/);
  assert.match(h.el.textContent, /log_no_entries/);
  assert.doesNotMatch(h.el.textContent, /log_events_title/);
  assert.doesNotMatch(h.el.textContent, /log_events_loaded_count/);
});

test("canonical event refresh replaces the loaded count only after validation", async () => {
  const h = harness(), initial = h.load();
  h.requests[0].resolve({ entries: [], next_cursor: null }); await initial;
  await openEvents(h, eventPage([eventEntry({ event_id: "3" }), eventEntry({ event_id: "2" })]));
  const refresh = () => h.el.querySelectorAll("button")[0].listeners.click();
  let pending = refresh();
  assert.match(h.el.textContent, /log_events_loaded_count: 2/);
  h.requests.at(-1).resolve(eventPage([eventEntry()], null, { complete: true })); await pending;
  assert.match(h.el.textContent, /log_events_loaded_count: 2/);
  assert.match(h.el.textContent, /log_stale/);
  assert.match(h.el.textContent, /log_events_error_malformed/);
  pending = refresh();
  h.requests.at(-1).resolve(eventPage([])); await pending;
  assert.match(h.el.textContent, /log_events_loaded_count: 0/);
  assert.doesNotMatch(h.el.textContent, /log_stale|log_events_error/);
  assert.equal(h.requests.length, 4);
});

test("canonical events teardown aborts paging and ignores a late page", async () => {
  const h = harness(), first = h.load();
  h.requests[0].resolve({ entries: [sample("event")], next_cursor: null }); await first;
  await openEvents(h, eventPage([eventEntry({ event_id: "5", code: "kept" })], "5"));
  const paging = h.more().listeners.click();
  h.context.window.location.hash = "#diagnostics"; h.section.hidden = true;
  h.windowListeners.hashchange(); await paging;
  assert.equal(h.requests.at(-1).options.signal.aborted, true);
  assert.deepEqual(Object.keys(h.windowListeners), []);
  assert.deepEqual(Object.keys(h.documentListeners), []);
  h.requests.at(-1).resolve(eventPage([eventEntry({ event_id: "4", code: "late" })], null));
  await h.flush();
  assert.match(h.el.textContent, /kept/);
  assert.doesNotMatch(h.el.textContent, /late/);
  assert.equal(h.el.querySelectorAll("tbody")[0].children.length, 1);
});

test("owner lifecycle events render their entity link and carry no serial", async () => {
  const h = harness(), first = h.load();
  h.requests[0].resolve({ entries: [sample("event")], next_cursor: null }); await first;
  const event = eventEntry({ event_id: "9", event_type: "config_committed",
    severity: "unknown", source: "owner", code: "import", link: "42", link_kind: "revision" });
  delete event.serial;
  await openEvents(h, eventPage([event]));
  const row = h.el.querySelectorAll("tbody")[0].children[0];
  assert.equal(row.children[3].textContent, "owner");
  assert.equal(row.children[4].textContent, "\u2014");
  assert.equal(row.children[6].textContent, "revision 42");
});

test("a malformed owner link is rejected rather than rendered", async () => {
  const h = harness(), first = h.load();
  h.requests[0].resolve({ entries: [sample("event")], next_cursor: null }); await first;
  const event = eventEntry({ event_id: "9", event_type: "config_reset",
    severity: "unknown", source: "owner", code: "reset", link: "42", link_kind: "operation" });
  delete event.serial;
  await openEvents(h, eventPage([event]));
  assert.match(h.el.textContent, /log_events_error_malformed/);
});
