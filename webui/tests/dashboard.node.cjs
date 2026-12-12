const { test } = require("node:test");
const assert = require("node:assert/strict");
const vm = require("node:vm");
const fs = require("node:fs");
const path = require("node:path");

class Element {
  constructor() { this.children = []; this.text = ""; this.attributes = {}; }
  appendChild(child) { this.children.push(child); return child; }
  set innerHTML(value) { this.text = value; this.children = []; }
  set textContent(value) { this.text = String(value); this.children = []; }
  get textContent() { return [this.text, ...this.children.map(child => child.textContent)].join(" "); }
  setAttribute(name, value) { this.attributes[name] = value; }
  addEventListener(name, callback) { this[name] = callback; }
}

function harness(locale) {
  const el = new Element();
  const dashboard = { hidden: false };
  const requests = [];
  let now = 0, nextTimer = 0;
  const timers = new Map();
  const target = () => ({
    listeners: {},
    addEventListener(name, fn) { (this.listeners[name] ||= new Set()).add(fn); },
    removeEventListener(name, fn) { this.listeners[name]?.delete(fn); },
    dispatch(name, event = {}) { for (const fn of [...(this.listeners[name] || [])]) fn(event); },
  });
  const window = target();
  window.location = { hash: "#dashboard" };
  const document = Object.assign(target(), {
    hidden: false,
    getElementById: id => id === "dashboard" ? dashboard :
      ["skip-link", "status-line"].includes(id) ? null : el,
    createElement: () => new Element(),
  });
  const context = vm.createContext({
    document, window, AbortController, performance: { now: () => now },
    state: { connected: true }, SNAPSHOT_MAX_AGE_MS: 6000, STATUS_MAX_AGE_MS: 60000,
    snapshotFresh: () => true, liveHealth: () => "unknown",
    setState: patch => Object.assign(context.state, patch),
    currentRoute: () => window.location.hash === "#control" ? "control" : "dashboard",
    setTimeout: (fn, delay) => { const id = ++nextTimer; timers.set(id, { fn, at: now + delay }); return id; },
    clearTimeout: id => timers.delete(id),
    t: key => key,
    getJson: (url, options) => new Promise((resolve, reject) => requests.push({ url, options, resolve, reject })),
  });
  const stateSource = fs.readFileSync(path.join(__dirname, "..", "js", "state.js"), "utf8");
  vm.runInContext(stateSource.slice(stateSource.indexOf("function validBudgetProjection"), stateSource.indexOf("let statusReceivedAt")), context);
  if (locale) {
    vm.runInContext(fs.readFileSync(path.join(__dirname, "..", "js", "i18n.js"), "utf8"), context);
    vm.runInContext(`currentLocale = "${locale}"`, context);
  }
  for (const file of ["components/status-card.js", "components/log-list.js", "sections/logs.js", "sections/dashboard.js"]) {
    vm.runInContext(fs.readFileSync(path.join(__dirname, "..", "js", file), "utf8"), context);
  }
  return { el, dashboard, document, window, requests, load: cursor => context.loadDashboardLogs(cursor),
    loadEvents: () => context.loadDashboardEvents(), loadBudget: () => context.loadDashboardBudget(),
    invalidateBudget: () => context.invalidateDashboardBudget(), state: context.state,
    canRefresh: () => context.dashboardBudgetCanRefresh(),
    renderCard: () => context.renderStatusCard(el, null, null, null), setLocale: locale => context.setLocale(locale),
    setTime: value => { now = value; },
    advance: value => {
      now += value;
      for (const [id, timer] of [...timers]) if (timer.at <= now) { timers.delete(id); timer.fn(); }
    },
    timers };
}

test("Home budget converts canonical uint64 microlitres exactly and qualifies uncertainty", async () => {
  for (const locale of ["en", "ru"]) {
    for (const [ul, expected] of [["0", "0 ml"], ["1", "0.001 ml"], ["1000000", "1 000 ml"],
      ["18446744073709551615", "18 446 744 073 709 551.615 ml"]]) {
      const h = harness(locale);
      const pending = h.loadBudget();
      assert.equal(h.requests[0].url, "/budget");
      h.requests[0].resolve({ tank_known: true, uncertain: false, spendable_ul: ul });
      await pending;
      assert.ok(h.el.textContent.includes(expected));
      assert.match(h.el.textContent, locale === "en" ? /not a measured tank level or permission/ : /не измеренный уровень бака или разрешение/);
      assert.equal(h.requests.length, 1);
    }
    const h = harness(locale);
    const pending = h.loadBudget();
    h.requests[0].resolve({ tank_known: true, uncertain: true, spendable_ul: "1" });
    await pending;
    assert.match(h.el.textContent, locale === "en" ? /0\.001 ml \(uncertain\)/ : /0\.001 ml \(неопределённо\)/);
  }
});

test("Home bounds budget from request start and fences abort-resistant responses", async () => {
  for (const fail of [false, true]) {
    const h = harness("en");
    const old = h.loadBudget();
    assert.equal(h.canRefresh(), false);
    h.advance(60000);
    assert.equal(h.requests[0].options.signal.aborted, true);
    assert.equal(h.canRefresh(), true);
    const fresh = h.loadBudget();
    h.requests[1].resolve({ tank_known: true, uncertain: false, spendable_ul: "1000" });
    await fresh;
    if (fail) h.requests[0].reject(new Error("late"));
    else h.requests[0].resolve({ tank_known: true, uncertain: false, spendable_ul: "9999" });
    await old;
    assert.match(h.el.textContent, /Spendable water 1 ml/);
    assert.equal(h.requests.length, 2);
  }
  const h = harness("en");
  const pending = h.loadBudget();
  h.advance(20000);
  h.requests[0].resolve({ tank_known: true, uncertain: false, spendable_ul: "1000" });
  await pending;
  h.advance(39999);
  assert.match(h.el.textContent, /Spendable water 1 ml/);
  h.advance(1);
  assert.match(h.el.textContent, /Spendable water unavailable/);
});

test("Home fences hidden, departed and disconnected budget reads until deliberate retry", async () => {
  for (const gap of ["hidden", "route", "transport"]) {
    const h = harness("en");
    const pending = h.loadBudget();
    if (gap === "hidden") h.document.hidden = true;
    if (gap === "route") h.window.location.hash = "#control";
    if (gap === "transport") h.state.connected = false;
    h.invalidateBudget();
    assert.equal(h.requests[0].options.signal.aborted, true);
    h.requests[0].resolve({ tank_known: true, uncertain: false, spendable_ul: "1000" });
    await pending;
    assert.match(h.el.textContent, /Spendable water unavailable/);
    assert.equal(h.canRefresh(), false);
    h.document.hidden = false; h.window.location.hash = "#dashboard"; h.state.connected = true;
    assert.equal(h.requests.length, 1);
    const retry = h.loadBudget();
    h.requests[1].resolve({ tank_known: true, uncertain: false, spendable_ul: "0" });
    await retry;
    assert.match(h.el.textContent, /Spendable water 0 ml/);
  }
});

test("Home budget rejects unknown, malformed, expired and failed receipts without polling", async () => {
  for (const value of [null, 1, "", "01", "-1", "+1", "1.0", " 1", "18446744073709551616", "1".repeat(21)]) {
    const h = harness("en");
    const pending = h.loadBudget();
    h.requests[0].resolve({ tank_known: true, uncertain: false, spendable_ul: value });
    await pending;
    assert.match(h.el.textContent, /Spendable water unavailable/);
  }
  for (const patch of [{ tank_known: false }, { tank_known: 1 }, { uncertain: null }, { uncertain: undefined }]) {
    const h = harness("ru");
    const pending = h.loadBudget();
    h.requests[0].resolve({ tank_known: true, uncertain: false, spendable_ul: "1", ...patch });
    await pending;
    assert.match(h.el.textContent, /Доступная вода недоступно/);
  }
  const h = harness("en");
  let pending = h.loadBudget();
  h.requests[0].resolve({ tank_known: true, uncertain: false, spendable_ul: "1000" });
  await pending;
  h.advance(59999);
  h.renderCard();
  assert.match(h.el.textContent, /Spendable water 1 ml/);
  h.advance(1);
  assert.match(h.el.textContent, /Spendable water unavailable/);
  assert.equal(h.requests.length, 1);
  pending = h.loadBudget();
  h.requests[1].reject(new Error("offline"));
  await pending;
  assert.match(h.el.textContent, /Spendable water unavailable/);
});

function event(id, overrides = {}) {
  return { event_id: String(id), event_type: "fault_raised", severity: "unknown",
    source: "wc", code: "rs485", time_us: "0", time_basis: "owner_monotonic_us_not_utc",
    ...overrides };
}

function eventPage(entries = [], overrides = {}) {
  return { entries, retained: entries.length, truncated: false, complete: false,
    next_cursor: null, ...overrides };
}

test("Home history failure is unavailable, not a successful empty history", async () => {
  const h = harness();
  const loading = h.load(null);
  assert.equal(h.requests[0].url, "/history/logs?channel=any&limit=20");
  h.requests[0].reject(new Error("offline"));
  await loading;
  assert.match(h.el.textContent, /status_unavailable/);
  assert.doesNotMatch(h.el.textContent, /log_no_entries/);
  assert.equal(h.el.children.at(-1).attributes.role, "status");

  const retry = h.load(null);
  h.requests[1].resolve({ entries: [], next_cursor: null });
  await retry;
  assert.match(h.el.textContent, /log_no_entries/);
  assert.doesNotMatch(h.el.textContent, /status_unavailable/);
});

test("Home malformed history envelopes cannot masquerade as empty evidence", async () => {
  for (const response of [null, {}, { entries: null }, { entries: {} }]) {
    const h = harness();
    const loading = h.load(null);
    h.requests[0].resolve(response);
    await loading;
    assert.match(h.el.textContent, /status_unavailable/);
    assert.doesNotMatch(h.el.textContent, /log_no_entries/);
  }
});

test("Home paging failure preserves scalar evidence and allows the same page to be retried", async () => {
  const h = harness();
  const loading = h.load(null);
  h.requests[0].resolve({ entries: [{ channel: "temperature", value: 23 }], next_cursor: 0 });
  await loading;
  const paging = h.el.children.at(-1).click();
  const pending = h.requests[1];
  assert.match(pending.url, /&cursor=0$/);
  pending.reject(new Error("offline"));
  await paging;
  assert.match(h.el.textContent, /temperature/);
  assert.match(h.el.textContent, /status_unavailable/);
  assert.doesNotMatch(h.el.textContent, /log_no_entries/);
  const retry = h.el.children.at(-2).click();
  assert.equal(h.requests[2].url, pending.url);
  h.requests[2].resolve({ entries: [{ channel: "light", value: 321 }], next_cursor: null });
  await retry;
  assert.match(h.el.textContent, /temperature/);
  assert.match(h.el.textContent, /light/);
  assert.doesNotMatch(h.el.textContent, /status_unavailable/);
});

test("Home refresh supersedes both late success and late failure from older requests", async () => {
  for (const fail of [false, true]) {
    const h = harness();
    const older = h.load(null);
    const newer = h.load(null);
    h.requests[1].resolve({ entries: [{ channel: "new-evidence", value: 1 }], next_cursor: null });
    await newer;
    if (fail) h.requests[0].reject(new Error("old failure"));
    else h.requests[0].resolve({ entries: [{ channel: "old-evidence", value: 2 }], next_cursor: 99 });
    await older;
    assert.match(h.el.textContent, /new-evidence/);
    assert.doesNotMatch(h.el.textContent, /old-evidence|status_unavailable|log_show_more/);
  }
});

test("Home failed refresh does not relabel old rows as current or resurrect them on retry", async () => {
  const h = harness();
  const initial = h.load(null);
  h.requests[0].resolve({ entries: [{ channel: "old-evidence", value: 1 }], next_cursor: 5 });
  await initial;
  const refresh = h.load(null);
  h.requests[1].reject(new Error("offline"));
  await refresh;
  assert.doesNotMatch(h.el.textContent, /old-evidence|log_no_entries|log_show_more/);
  assert.match(h.el.textContent, /status_unavailable/);
  const retry = h.load(null);
  h.requests[2].resolve({ entries: [], next_cursor: null });
  await retry;
  assert.doesNotMatch(h.el.textContent, /old-evidence|status_unavailable/);
  assert.match(h.el.textContent, /log_no_entries/);
});


test("Home canonical events are typed and failures stay unavailable", async () => {
  const h = harness();
  const loading = h.loadEvents();
  assert.equal(h.requests[0].url, "/history/events?limit=5");
  h.requests[0].resolve(eventPage([
    event(2), event(1, { event_type: "config_reset", source: "owner", code: "reset" }),
  ]));
  await loading;
  assert.match(h.el.textContent, /fault_raised wc: rs485/);
  assert.match(h.el.textContent, /config_reset owner: reset/);
  assert.match(h.el.textContent, /dashboard_events_retained/);

  const failed = harness();
  const pending = failed.loadEvents();
  failed.requests[0].reject(new Error("offline"));
  await pending;
  assert.match(failed.el.textContent, /status_unavailable/);
  assert.doesNotMatch(failed.el.textContent, /dashboard_events_empty/);

  const malformed = harness();
  const bad = malformed.loadEvents();
  malformed.requests[0].resolve({ entries: {} });
  await bad;
  assert.match(malformed.el.textContent, /status_unavailable/);
});

test("Home displays exact canonical recorded times with the non-UTC basis", async () => {
  for (const [locale, label, basis] of [
    ["en", "Owner-monotonic time (µs)", "owner-monotonic microseconds; not UTC or wall time"],
    ["ru", "Монотонное время владельца (µs)", "монотонные микросекунды владельца; не UTC и не календарное время"],
  ]) {
    const h = harness(locale);
    const pending = h.loadEvents();
    h.requests[0].resolve(eventPage([
      event(2, { time_us: "18446744073709551615" }),
      event(1, { time_us: "-9223372036854775808" }),
    ]));
    await pending;
    const rows = h.el.children[1].children;
    assert.ok(rows[0].textContent.includes(label + ": 18446744073709551615"));
    assert.ok(rows[1].textContent.includes(label + ": -9223372036854775808"));
    assert.ok(h.el.textContent.includes("owner_monotonic_us_not_utc"));
    assert.ok(h.el.textContent.includes(basis));
  }
});

test("Home canonical events ignore superseded successes and failures", async () => {
  for (const fail of [false, true]) {
    const h = harness();
    const old = h.loadEvents();
    const latest = h.loadEvents();
    assert.equal(h.requests[0].options.signal.aborted, true);
    h.requests[1].resolve(eventPage([event(2, { code: "new-evidence" })]));
    await latest;
    if (fail) h.requests[0].reject(new Error("old failure"));
    else h.requests[0].resolve(eventPage([event(1, { code: "old-evidence" })]));
    await old;
    assert.match(h.el.textContent, /new-evidence/);
    assert.doesNotMatch(h.el.textContent, /old-evidence|status_unavailable/);
  }
});

test("Home retains validated event pages with an accessible localized marker until current validation", async () => {
  for (const locale of ["en", "ru"]) {
    const h = harness(locale);
    const initial = h.loadEvents();
    h.requests[0].resolve(eventPage([event(3, { code: "kept" })]));
    await initial;
    const old = h.loadEvents();
    const marker = h.el.children.at(-1);
    assert.equal(marker.attributes.role, "status");
    assert.match(marker.textContent, locale === "en" ? /Last-known events/ : /Последние известные события/);
    const latest = h.loadEvents();
    h.requests[1].resolve(eventPage([event(2, { code: "late" })]));
    await old;
    assert.match(h.el.textContent, /kept/);
    assert.equal(h.el.children.at(-1), marker);
    h.requests[2].resolve(eventPage([event(1, { severity: "bad" })]));
    await latest;
    assert.match(h.el.textContent, /kept/);
    assert.equal(h.el.children.at(-1), marker);
    const retry = h.loadEvents();
    h.requests[3].resolve(eventPage());
    await retry;
    assert.doesNotMatch(h.el.textContent, /kept|Last-known|Последние известные/);
    assert.match(h.el.textContent, locale === "en" ? /No retained/ : /нет сохранённых/);
  }
});

test("Home marks retained events on hide and simulated persisted suspension, including failed restore", async () => {
  for (const persisted of [false, true]) {
    const h = harness();
    const initial = h.loadEvents();
    h.requests[0].resolve(eventPage([event(1, { code: "kept" })]));
    await initial;
    if (persisted) h.window.dispatch("pagehide", { persisted: true });
    else { h.document.hidden = true; h.document.dispatch("visibilitychange"); }
    assert.match(h.el.textContent, /kept.*dashboard_events_last_known/);
    if (persisted) h.window.dispatch("pageshow", { persisted: true });
    else { h.document.hidden = false; h.document.dispatch("visibilitychange"); }
    h.requests[1].reject(new Error("offline"));
    await new Promise(resolve => setImmediate(resolve));
    assert.match(h.el.textContent, /kept.*dashboard_events_last_known/);
  }
});

test("Home bounds event page receipt from request start and retains expired rows", async () => {
  const h = harness();
  const initial = h.loadEvents();
  h.advance(10000);
  h.requests[0].resolve(eventPage([event(1, { code: "kept" })]));
  await initial;
  h.advance(49999);
  assert.doesNotMatch(h.el.textContent, /dashboard_events_last_known/);
  h.advance(1);
  assert.match(h.el.textContent, /kept.*dashboard_events_last_known/);
  assert.equal(h.el.children.at(-1).attributes.role, "status");
  assert.equal(h.requests.length, 1);
  const late = h.loadEvents();
  h.advance(60000);
  h.requests[1].resolve(eventPage([event(2, { code: "too-late" })]));
  await late;
  assert.match(h.el.textContent, /kept.*dashboard_events_last_known/);
  assert.doesNotMatch(h.el.textContent, /too-late/);
  const fresh = h.loadEvents();
  h.requests[2].resolve(eventPage());
  await fresh;
  assert.match(h.el.textContent, /dashboard_events_empty/);
  assert.doesNotMatch(h.el.textContent, /kept|dashboard_events_last_known/);
  h.advance(60000);
  assert.match(h.el.textContent, /dashboard_events_empty.*dashboard_events_last_known/);
});

test("Home rejects invalid request clocks and expiry timer stops on route departure", async () => {
  for (const time of [-1, NaN, Infinity, 60000]) {
    const h = harness();
    const pending = h.loadEvents();
    h.setTime(time);
    h.requests[0].resolve(eventPage([event(1)]));
    await pending;
    assert.match(h.el.textContent, /status_unavailable/);
  }
  const h = harness();
  const pending = h.loadEvents();
  h.requests[0].resolve(eventPage([event(1, { code: "kept" })]));
  await pending;
  assert.equal(h.timers.size, 1);
  h.dashboard.hidden = true;
  h.window.dispatch("hashchange");
  assert.equal(h.timers.size, 0);
  h.advance(60000);
  assert.doesNotMatch(h.el.textContent, /dashboard_events_last_known/);
});

test("Home changes marker locale in place while refresh is pending", async () => {
  const h = harness("en");
  const initial = h.loadEvents();
  h.requests[0].resolve(eventPage([event(1, { code: "kept" })]));
  await initial;
  const refresh = h.loadEvents();
  const marker = h.el.children.at(-1);
  h.setLocale("ru");
  assert.equal(h.el.children.at(-1), marker);
  assert.match(marker.textContent, /Последние известные события/);
  assert.match(h.el.textContent, /kept/);
  assert.match(h.el.textContent, /Последние канонические события/);
  assert.match(h.el.textContent, /Важность: unknown/);
  assert.match(h.el.textContent, /Монотонное время владельца/);
  assert.match(h.el.textContent, /Обновить события/);
  h.setLocale("en");
  assert.match(marker.textContent, /Last-known events/);
  h.requests[1].reject(new Error("offline"));
  await refresh;
  assert.equal(h.el.children.at(-1), marker);
});

test("Home localizes fresh, empty and unavailable panels without replacing evidence", async () => {
  for (const kind of ["fresh", "empty", "unavailable"]) {
    const h = harness("en");
    const pending = h.loadEvents();
    if (kind === "unavailable") h.requests[0].reject(new Error("offline"));
    else h.requests[0].resolve(eventPage(kind === "fresh" ? [event(1, { code: "kept" })] : []));
    await pending;
    const children = [...h.el.children];
    h.setLocale("ru");
    assert.deepEqual(h.el.children, children);
    assert.match(h.el.textContent, /Последние канонические события/);
    if (kind === "fresh") assert.match(h.el.textContent, /kept.*Важность.*Монотонное время/);
    if (kind === "empty") assert.match(h.el.textContent, /нет сохранённых/);
    if (kind === "unavailable") assert.match(h.el.textContent, /недоступно.*Обновить события/);
    h.setLocale("en");
    assert.match(h.el.textContent, /Recent canonical events/);
  }
});

test("Home fences hashchange and hidden gaps before lifecycle handlers run", async () => {
  for (const gap of ["route", "hidden"]) {
    const h = harness();
    const initial = h.loadEvents();
    h.requests[0].resolve(eventPage([event(1, { code: "kept" })]));
    await initial;
    const pending = h.loadEvents();
    if (gap === "route") h.window.location.hash = "#control";
    else h.document.hidden = true;
    h.requests[1].resolve(eventPage([event(2, { code: "forbidden" })]));
    await pending;
    assert.match(h.el.textContent, /kept.*dashboard_events_last_known/);
    assert.doesNotMatch(h.el.textContent, /forbidden/);
    if (gap === "hidden") {
      assert.equal(h.requests[1].options.signal.aborted, true);
      h.document.hidden = false;
      h.document.dispatch("visibilitychange");
      assert.equal(h.requests.length, 3);
    }
  }
});

test("Home stale and unavailable retry controls issue deliberate reads", async () => {
  for (const fail of [false, true]) {
    const h = harness();
    const initial = h.loadEvents();
    if (fail) h.requests[0].reject(new Error("offline"));
    else h.requests[0].resolve(eventPage([event(1)]));
    await initial;
    if (!fail) h.advance(60000);
    const retry = h.el.children.find(child => child.textContent === "dashboard_events_refresh");
    retry.click();
    assert.equal(h.requests.length, 2);
    h.requests[1].reject(new Error("still offline"));
    await new Promise(resolve => setImmediate(resolve));
    const retryAgain = h.el.children.find(child => child.textContent === "dashboard_events_refresh");
    retryAgain.click();
    assert.equal(h.requests.length, 3);
    h.requests[2].resolve(eventPage());
    await new Promise(resolve => setImmediate(resolve));
    assert.match(h.el.textContent, /dashboard_events_empty/);
  }
});

test("Home retry is bounded and lifecycle-safe through hung reads and visibility return", async () => {
  for (const retained of [false, true]) {
    const h = harness("en");
    const initial = h.loadEvents();
    if (retained) h.requests[0].resolve(eventPage([event(1, { code: "kept" })]));
    else h.requests[0].reject(new Error("offline"));
    await initial;
    if (retained) h.advance(60000);
    const retry = h.el.children.find(child => child.textContent === "Refresh events");
    retry.click();
    assert.equal(h.requests.length, 2);
    assert.equal(retry.disabled, true);
    retry.click();
    assert.equal(h.requests.length, 2);
    h.setLocale("ru");
    assert.equal(retry.textContent, "Обновить события");
    if (retained) assert.match(h.el.textContent, /kept/);
    h.document.hidden = true;
    h.document.dispatch("visibilitychange");
    retry.click();
    assert.equal(h.requests.length, 2);
    h.document.hidden = false;
    h.document.dispatch("visibilitychange");
    assert.equal(h.requests.length, 3);
    assert.equal(retry.disabled, true);
    retry.click();
    assert.equal(h.requests.length, 3);
    h.advance(60000);
    assert.equal(h.requests[2].options.signal.aborted, true);
    const availableRetry = h.el.children.find(child => child.textContent === "Обновить события");
    assert.equal(availableRetry.disabled, false);
    availableRetry.click();
    assert.equal(h.requests.length, 4);
    h.window.location.hash = "#control";
    availableRetry.click();
    assert.equal(h.requests.length, 4);
    h.requests[3].resolve(eventPage([event(2, { code: "late" })]));
    h.requests[1].resolve(eventPage([event(3, { code: "older" })]));
    await new Promise(resolve => setImmediate(resolve));
    assert.doesNotMatch(h.el.textContent, /late|older/);
    if (retained) assert.match(h.el.textContent, /kept/);
  }
});

test("Home timed-out replies cannot alter timeout state or newer retry evidence", async () => {
  for (const retained of [false, true]) {
    for (const fail of [false, true]) {
      for (const afterNewer of [false, true]) {
        const h = harness("en");
        const initial = h.loadEvents();
        if (retained) h.requests[0].resolve(eventPage([event(1, { code: "kept" })]));
        else h.requests[0].reject(new Error("offline"));
        await initial;
        if (retained) h.advance(60000);
        h.el.children.find(child => child.textContent === "Refresh events").click();
        const timedOut = h.requests[1];
        h.advance(60000);
        assert.equal(timedOut.options.signal.aborted, true);
        if (retained) {
          assert.match(h.el.textContent, /kept.*Last-known events/);
          assert.equal(h.el.children.at(-1).attributes.role, "status");
        } else {
          assert.match(h.el.textContent, /unavailable/);
          assert.equal(h.el.children.find(child => child.attributes.role === "status").textContent, "unavailable");
        }
        h.el.children.find(child => child.textContent === "Refresh events").click();
        const newer = h.requests[2];
        const settleOld = async () => {
          if (fail) timedOut.reject(new Error("late failure"));
          else timedOut.resolve(eventPage([event(2, { code: "obsolete" })]));
          await new Promise(resolve => setImmediate(resolve));
        };
        if (!afterNewer) {
          await settleOld();
          assert.match(h.el.textContent, retained ? /kept.*Last-known events/ : /unavailable/);
          assert.doesNotMatch(h.el.textContent, /obsolete/);
        }
        newer.resolve(eventPage([event(3, { code: "newest" })]));
        await new Promise(resolve => setImmediate(resolve));
        if (afterNewer) await settleOld();
        assert.match(h.el.textContent, /newest/);
        assert.doesNotMatch(h.el.textContent, /kept|obsolete|Last-known events|unavailable/);
      }
    }
  }
});

test("Home canonical events reject malformed pages and rows without partial evidence", async () => {
  const good = event(2, { code: "valid-evidence" });
  const badPages = [
    {}, eventPage([], { complete: true }), eventPage([], { next_cursor: "1" }),
    eventPage([good, event(1, { severity: "bogus" })]),
    eventPage([good, event(1, { source: "pc" })]),
    eventPage([good, event(1, { time_basis: "utc" })]),
    ...[123, "", "01", "1.0", "18446744073709551616", null].map(time_us =>
      eventPage([good, event(1, { time_us })])),
    eventPage([good, event(1, { time_basis: null })]),
    eventPage([good, event(2)]), eventPage([event(1), good]),
    eventPage([good], { next_cursor: "1" }),
    eventPage([event(6), event(5), event(4), event(3), good, event(1)]),
  ];
  for (const page of badPages) {
    const h = harness();
    const pending = h.loadEvents();
    h.requests[0].resolve(page);
    await pending;
    assert.match(h.el.textContent, /status_unavailable/);
    assert.doesNotMatch(h.el.textContent, /valid-evidence|dashboard_events_empty|dashboard_events_retained/);
  }
});

test("Home canonical event requests are disposed on navigation and pagehide", async () => {
  for (const action of ["navigation", "pagehide"]) {
    for (const fail of [false, true]) {
      const h = harness();
      h.el.textContent = "original";
      const pending = h.loadEvents();
      if (action === "navigation") { h.dashboard.hidden = true; h.window.dispatch("hashchange"); }
      if (action === "pagehide") h.window.dispatch("pagehide");
      assert.equal(h.requests[0].options.signal.aborted, true);
      if (fail) h.requests[0].reject(new Error("offline"));
      else h.requests[0].resolve(eventPage([event(1)]));
      await pending;
      assert.equal(h.el.textContent, "original");
      assert.equal(h.window.listeners.hashchange.size, 0);
      assert.equal(h.document.listeners.visibilitychange.size, 0);
    }
  }
});

test("Home reloads a hidden pending event read on return and fences late replies", async () => {
  for (const fail of [false, true]) {
    const h = harness();
    h.el.textContent = "previous evidence";
    const old = h.loadEvents();
    h.document.hidden = true;
    h.document.dispatch("visibilitychange");
    assert.equal(h.requests[0].options.signal.aborted, true);
    h.document.hidden = false;
    h.document.dispatch("visibilitychange");
    assert.equal(h.requests.length, 2);
    h.requests[1].resolve(eventPage([event(2, { code: "fresh-evidence" })]));
    await new Promise(resolve => setImmediate(resolve));
    if (fail) h.requests[0].reject(new Error("late failure"));
    else h.requests[0].resolve(eventPage([event(1, { code: "stale-evidence" })]));
    await old;
    assert.match(h.el.textContent, /fresh-evidence/);
    assert.doesNotMatch(h.el.textContent, /stale-evidence|previous evidence|status_unavailable/);
  }
});

test("Home does not reload after route departure while hidden", async () => {
  const h = harness();
  const pending = h.loadEvents();
  h.document.hidden = true;
  h.document.dispatch("visibilitychange");
  h.dashboard.hidden = true;
  h.window.dispatch("hashchange");
  h.requests[0].resolve(eventPage([event(1)]));
  await pending;
  h.document.hidden = false;
  h.document.dispatch("visibilitychange");
  assert.equal(h.requests.length, 1);
  assert.equal(h.window.listeners.hashchange.size, 0);
  assert.equal(h.document.listeners.visibilitychange.size, 0);
  assert.equal(h.el.textContent, "");
});

test("Home resumes after an aborted read settles while hidden or starts hidden", async () => {
  for (const initiallyHidden of [false, true]) {
    const h = harness();
    h.document.hidden = initiallyHidden;
    const pending = h.loadEvents();
    if (!initiallyHidden) {
      h.document.hidden = true;
      h.document.dispatch("visibilitychange");
      h.requests[0].reject(new Error("aborted"));
    }
    await pending;
    h.document.hidden = false;
    h.document.dispatch("visibilitychange");
    const resumed = h.requests.at(-1);
    assert.equal(h.requests.length, initiallyHidden ? 1 : 2);
    resumed.resolve(eventPage([event(1, { code: "resumed" })]));
    await new Promise(resolve => setImmediate(resolve));
    assert.match(h.el.textContent, /resumed/);
  }
});

test("Home refreshes after settled success or failure on every visibility return", async () => {
  for (const fail of [false, true]) {
    const h = harness();
    const initial = h.loadEvents();
    if (fail) h.requests[0].reject(new Error("offline"));
    else h.requests[0].resolve(eventPage([event(1)]));
    await initial;
    for (let i = 1; i <= 2; i++) {
      h.document.hidden = true;
      h.document.dispatch("visibilitychange");
      h.document.hidden = false;
      h.document.dispatch("visibilitychange");
      assert.equal(h.requests.length, i + 1);
      h.requests[i].resolve(eventPage([event(i + 1, { code: "fresh-" + i })]));
      await new Promise(resolve => setImmediate(resolve));
      assert.match(h.el.textContent, new RegExp("fresh-" + i));
      for (const name of ["hashchange", "pagehide", "pageshow"]) {
        assert.equal(h.window.listeners[name].size, 1);
      }
      assert.equal(h.document.listeners.visibilitychange.size, 1);
    }
  }
});

test("Home restores persisted pages and fences replies from before pagehide", async () => {
  for (const fail of [false, true]) {
    const h = harness();
    const old = h.loadEvents();
    h.window.dispatch("pagehide", { persisted: true });
    assert.equal(h.requests[0].options.signal.aborted, true);
    h.document.hidden = true;
    h.document.dispatch("visibilitychange");
    h.document.hidden = false;
    h.document.dispatch("visibilitychange");
    assert.equal(h.requests.length, 1);
    h.window.dispatch("pageshow", { persisted: true });
    assert.equal(h.requests.length, 2);
    h.requests[1].resolve(eventPage([event(2, { code: "restored" })]));
    await new Promise(resolve => setImmediate(resolve));
    if (fail) h.requests[0].reject(new Error("late failure"));
    else h.requests[0].resolve(eventPage([event(1, { code: "stale" })]));
    await old;
    assert.match(h.el.textContent, /restored/);
    assert.doesNotMatch(h.el.textContent, /stale|status_unavailable/);
    assert.equal(h.window.listeners.pageshow.size, 1);
  }
});

test("Home does not restore a persisted page after route departure", async () => {
  const h = harness();
  const pending = h.loadEvents();
  h.window.dispatch("pagehide", { persisted: true });
  h.dashboard.hidden = true;
  h.window.dispatch("hashchange");
  h.window.dispatch("pageshow", { persisted: true });
  h.requests[0].resolve(eventPage([event(1, { code: "stale" })]));
  await pending;
  assert.equal(h.requests.length, 1);
  assert.equal(h.el.textContent, "");
  for (const name of ["hashchange", "pagehide", "pageshow"]) {
    assert.equal(h.window.listeners[name].size, 0);
  }
  assert.equal(h.document.listeners.visibilitychange.size, 0);
});
