const { test, expect } = require("@playwright/test");

const authority = "a".repeat(32);
const intentKey = "watering.owner.intent.v1";
const labels = {
  en: { start: "START reviewed manual IRG", title: "Confirm manual irrigation START",
    cancel: "Cancel manual START", confirm: "Confirm manual START" },
  ru: { start: "START проверенного ручного IRG", title: "Подтвердить ручной START полива",
    cancel: "Отменить ручной START", confirm: "Подтвердить ручной START" },
};

// Every mutation is fulfilled locally, including START and ABORT. No active
// owner or hardware fixture is used; only the static UI and unrelated reads
// come from the ephemeral server.
async function fixture(page, locale, holdAuthority = false) {
  const writes = [], authorityReads = [];
  let releaseAbort, abortArrived, startArrived, releaseAuthority, authorityArrived;
  const abortPending = new Promise(resolve => { releaseAbort = resolve; });
  const abortReceived = new Promise(resolve => { abortArrived = resolve; });
  const startReceived = new Promise(resolve => { startArrived = resolve; });
  const authorityPending = new Promise(resolve => { releaseAuthority = resolve; });
  const authorityReceived = new Promise(resolve => { authorityArrived = resolve; });
  await page.addInitScript(({ key, confirmLabels }) => {
    window.reviewTest = { starts: [], confirmations: [], authority: [] };
    const fetchOriginal = window.fetch;
    window.fetch = function(input, options) {
      const url = new URL(typeof input === "string" ? input : input.url, location.href);
      if (url.pathname === "/api/v1/operations/start") {
        window.reviewTest.starts.push({ intent: localStorage.getItem(key), body: options && options.body });
      }
      const started = performance.now();
      const pending = fetchOriginal.apply(this, arguments);
      if (url.pathname !== "/api/v1/operations/authority") return pending;
      return pending.then(response => {
        const json = response.json.bind(response);
        response.json = async () => {
          const value = await json();
          window.reviewTest.authority.push({ status: response.status, value,
            elapsed: performance.now() - started, aborted: options.signal.aborted });
          return value;
        };
        return response;
      });
    };
    const addOriginal = EventTarget.prototype.addEventListener;
    EventTarget.prototype.addEventListener = function(type, listener, options) {
      if (type === "click" && this instanceof HTMLButtonElement && confirmLabels.includes(this.textContent)) {
        const original = listener;
        listener = function(event) {
          const result = original.call(this, event);
          window.reviewTest.confirmations.push(Promise.resolve(result));
          return result;
        };
      }
      return addOriginal.call(this, type, listener, options);
    };
  }, { key: intentKey, confirmLabels: Object.values(labels).map(value => value.confirm) });
  await page.route("**/*", async route => {
    const request = route.request(), url = new URL(request.url());
    if (!["GET", "HEAD", "OPTIONS"].includes(request.method())) {
      const write = { path: url.pathname, method: request.method(), body: request.postData() };
      writes.push(write);
      if (url.pathname === "/api/v1/operations/abort") {
        abortArrived();
        await abortPending;
        return route.fulfill({ json: { abort_requested: true, completion: "pending", control_suspended: true,
          recovery_required: false, recovery_commands_pending: true, durable_result: 0, ready: false, durable: true } });
      }
      if (url.pathname === "/api/v1/operations/start") {
        startArrived();
      }
      return route.fulfill({ status: 503, json: { error: "intercepted" } });
    }
    if (url.pathname === "/api/v1/operations/authority") {
      authorityReads.push(url.pathname);
      if (holdAuthority && authorityReads.length === 1) { authorityArrived(); await authorityPending; }
      return route.fulfill({ json: { identity: authority } });
    }
    if (url.pathname === "/api/v1/control/run") return route.fulfill({ json: {
      state_unavailable: false, run: { phase: "open", owned: true, revoked: false,
        closed: false, config_revision: "7", close: { desired_enable_on_restart: false } }
    } });
    if (url.pathname === "/api/v1/config/owner") return route.fulfill({ json: {
      attached: true, available: true, durable: true, revision: "7"
    } });
    if (url.pathname === "/api/v1/config/owner/zones") return route.fulfill({ json: {
      available: true, revision: "7", offset: 0, total: 1, next_offset: null,
      zones: [{ id: "42", pc_serial: 1, vc_serial: 1, outlet: 0, plant_count: 2,
        enabled: 1, manual_dose_ul: "50000", manual_basis: 1,
        manual_max_runtime_us: "60000000", volume_limit_ul: "1000000" }]
    } });
    return route.continue();
  });
  await page.goto("/#dashboard");
  await expect(page.locator("#dashboard")).toBeVisible();
  await expect(page.locator("#safety-controls button")).toBeVisible();
  // There is no locale picker or persistence; set it before navigating to the
  // section, whose real route transition renders all dynamic labels anew.
  await page.evaluate(value => setLocale(value), locale);
  const controlLink = page.locator('.app-nav a[data-route="control"]');
  await tabTo(page, controlLink);
  await page.keyboard.press("Enter");
  await expect(page.locator("#control")).toBeVisible();
  const text = labels[locale];
  const start = page.getByRole("button", { name: text.start, exact: true });
  await expect(start).toBeEnabled();
  await tabTo(page, start);
  const dialog = page.getByRole("dialog", { name: text.title });
  const cancel = dialog.getByRole("button", { name: text.cancel, exact: true });
  const open = async () => {
    await expect(start).toBeFocused();
    await page.keyboard.press("Enter");
    await expect(dialog).toBeVisible();
    await expect(cancel).toBeFocused();
  };
  const noIntent = async () => expect(await page.evaluate(key => localStorage.getItem(key), intentKey)).toBeNull();
  const waitConfirm = async count => {
    await expect.poll(() => page.evaluate(() => window.reviewTest.confirmations.length)).toBe(count);
    await page.evaluate(async () => Promise.all(window.reviewTest.confirmations));
  };
  return { writes, authorityReads, abortReceived, startReceived, releaseAbort, authorityReceived,
    releaseAuthority, start, dialog, open, noIntent, waitConfirm, text };
}

async function tabTo(page, target) {
  for (let i = 0; i < 100; i++) {
    if (await target.evaluate(el => el === document.activeElement)) return;
    await page.keyboard.press("Tab");
  }
  await expect(target).toBeFocused();
}

for (const locale of ["en", "ru"]) {
  test(`WUI-14 cancellation and ABORT fence (${locale})`, async ({ page }) => {
    const f = await fixture(page, locale);
    await f.open();
    await page.keyboard.press("Enter");
    await expect(f.dialog).toHaveCount(0);
    await expect(f.start).toBeFocused();
    await f.open();
    await page.keyboard.press("Escape");
    await expect(f.dialog).toHaveCount(0);
    await expect(f.start).toBeFocused();
    await f.noIntent();
    expect(f.writes).toEqual([]);

    await f.open();
    const staleConfirm = await f.dialog.getByRole("button", { name: f.text.confirm, exact: true }).elementHandle();
    const abort = page.locator("#safety-controls button");
    await tabTo(page, abort);
    await expect(f.dialog).toBeVisible();
    await page.keyboard.press("Enter");
    await f.abortReceived;
    await expect(f.dialog).toHaveCount(0);
    await staleConfirm.evaluate(button => button.click());
    await f.waitConfirm(1);
    await f.noIntent();
    expect(f.writes).toEqual([{ path: "/api/v1/operations/abort", method: "POST", body: "{}" }]);
    f.releaseAbort();
    await expect(abort).toBeEnabled();
    await staleConfirm.evaluate(button => button.click());
    await f.waitConfirm(2);
    await f.noIntent();
    expect(f.authorityReads).toHaveLength(0);
    expect(await page.evaluate(() => window.reviewTest.starts)).toEqual([]);
    expect(f.writes).toHaveLength(1);
  });

  test(`WUI-14 intercepted confirmation persists intent before START (${locale})`, async ({ page }) => {
    const f = await fixture(page, locale);
    await f.open();
    await page.keyboard.press("Shift+Tab");
    await expect(f.dialog.getByRole("button", { name: f.text.confirm, exact: true })).toBeFocused();
    await page.keyboard.press("Enter");
    await f.startReceived;
    expect(f.authorityReads).toHaveLength(2);
    expect(f.writes).toHaveLength(1);
    const write = f.writes[0], body = JSON.parse(write.body);
    expect(write).toMatchObject({ path: "/api/v1/operations/start", method: "POST" });
    expect(body).toEqual({ zone_id: "42", expected_revision: "7", idempotency_key: expect.stringMatching(/^[a-f0-9]{32}$/) });
    expect(body.idempotency_key).not.toBe("0".repeat(32));
    const snapshots = await page.evaluate(() => window.reviewTest.starts);
    expect(snapshots).toHaveLength(1);
    expect(JSON.parse(snapshots[0].body)).toEqual(body);
    expect(JSON.parse(snapshots[0].intent)).toEqual({ authority, transport_version: 1, ambiguous: false, in_flight: true,
      rejected: false, body });
  });

  for (const completeAbortFirst of [false, true]) test(`WUI-14 ${completeAbortFirst ? "completed" : "pending"} ABORT fences authority preflight (${locale})`, async ({ page }) => {
    const f = await fixture(page, locale, true);
    await f.open();
    await page.keyboard.press("Shift+Tab");
    await expect(f.dialog.getByRole("button", { name: f.text.confirm, exact: true })).toBeFocused();
    await page.keyboard.press("Enter");
    await f.authorityReceived;
    await f.noIntent();
    const abort = page.locator("#safety-controls button");
    await tabTo(page, abort);
    await page.keyboard.press("Enter");
    await f.abortReceived;
    if (completeAbortFirst) {
      f.releaseAbort();
      await expect(abort).toBeEnabled();
    }
    f.releaseAuthority();
    await f.waitConfirm(1);
    const observed = await page.evaluate(() => window.reviewTest.authority);
    expect(observed).toHaveLength(1);
    expect(observed[0]).toMatchObject({ status: 200, value: { identity: authority }, aborted: false });
    expect(observed[0].elapsed).toBeLessThan(3000);
    await f.noIntent();
    expect(f.authorityReads).toHaveLength(1);
    expect(await page.evaluate(() => window.reviewTest.starts)).toEqual([]);
    expect(f.writes).toEqual([{ path: "/api/v1/operations/abort", method: "POST", body: "{}" }]);
    if (!completeAbortFirst) {
      f.releaseAbort();
      await expect(abort).toBeEnabled();
    }
    await f.noIntent();
    expect(await page.evaluate(() => window.reviewTest.starts)).toEqual([]);
    expect(f.writes).toHaveLength(1);
  });
}
