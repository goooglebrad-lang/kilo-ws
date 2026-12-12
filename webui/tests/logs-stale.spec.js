const { test, expect } = require("@playwright/test");

test("simulated persisted pagehide/pageshow keeps stale Logs until keyboard refresh", async ({ page }) => {
  await page.addInitScript(() => {
    window.EventSource = class {
      constructor() { window.testStream = this; this.listeners = {}; }
      addEventListener(name, fn) { this.listeners[name] = fn; }
      close() {}
    };
  });
  let reads = 0;
  let refreshed = false;
  const writes = [];
  page.on("request", request => {
    if (!["GET", "HEAD", "OPTIONS"].includes(request.method())) writes.push(request.url());
  });
  await page.route("**/api/v1/history/logs?**", async route => {
    reads++;
    await route.fulfill({ json: { entries: [{ channel: refreshed ? "fresh" : "kept", value: 1 }], next_cursor: 20 } });
  });
  await page.goto("/#dashboard");
  await page.evaluate(() => {
    window.emitLogsSnapshot = () => window.testStream.listeners.snapshot({ data: JSON.stringify({
      source: "legacy", state: "ready", mode: "auto", degraded: false, watering_active: false, run_status: "idle"
    }) });
    window.emitLogsSnapshot();
    setLocale("ru");
    location.hash = "#logs";
  });
  const list = page.locator("#logs-list");
  await expect(list).toContainText("kept");
  const initialReads = reads;
  const more = list.locator("button.show-more");
  await expect(more).toBeEnabled();
  await page.evaluate(() => window.dispatchEvent(new PageTransitionEvent("pagehide", { persisted: true })));
  await expect(list).toContainText("Данные устарели или соединение отсутствует");
  await expect(list).toContainText("kept");
  await expect(more).toBeDisabled();
  await page.evaluate(() => window.dispatchEvent(new PageTransitionEvent("pageshow", { persisted: true })));
  await expect(list.locator("button").first()).toBeDisabled();
  await page.evaluate(() => window.emitLogsSnapshot());
  await expect(more).toBeDisabled();
  expect(reads).toBe(initialReads);
  const refresh = list.locator("button").first();
  await expect(refresh).toBeEnabled();
  refreshed = true;
  await refresh.focus();
  await page.keyboard.press("Enter");
  await expect(list).toContainText("fresh");
  await expect(list).not.toContainText("Данные устарели или соединение отсутствует");
  await expect(list.locator("button.show-more")).toBeEnabled();
  expect(reads).toBe(initialReads + 1);
  expect(writes).toEqual([]);
});

test("Events count reflects validated loaded pages, failures and refresh", async ({ page }) => {
  await page.addInitScript(() => {
    window.EventSource = class {
      constructor() { window.testStream = this; this.listeners = {}; }
      addEventListener(name, fn) { this.listeners[name] = fn; }
      close() {}
    };
  });
  const writes = [];
  page.on("request", request => {
    if (!["GET", "HEAD", "OPTIONS"].includes(request.method())) writes.push(request.url());
  });
  await page.route("**/api/v1/history/logs?**", route => route.fulfill({ json: { entries: [], next_cursor: null } }));
  let reads = 0;
  const event = id => ({ event_id: id, event_type: "fault_raised", severity: "error",
    source: "wc", code: "E1", time_us: "1", time_basis: "owner_monotonic_us_not_utc" });
  await page.route("**/api/v1/history/events?**", async route => {
    if (new URL(route.request().url()).searchParams.get("limit") !== "20") {
      return route.fulfill({ json: { entries: [], next_cursor: null, retained: 0,
        truncated: false, complete: false } });
    }
    reads++;
    if (reads === 2) return route.fulfill({ status: 503, body: "unavailable" });
    const entries = reads === 1 ? [event("3"), event("2")] : [];
    await route.fulfill({ json: { entries, next_cursor: reads === 1 ? "2" : null,
      retained: 20, truncated: false, complete: false } });
  });
  await page.goto("/#dashboard");
  await page.evaluate(() => {
    window.testStream.listeners.snapshot({ data: JSON.stringify({ source: "legacy", state: "ready",
      mode: "auto", degraded: false, watering_active: false, run_status: "idle" }) });
    location.hash = "#logs";
  });
  const list = page.locator("#logs-list");
  await expect(list).not.toContainText("Loaded validated canonical events");
  await list.getByRole("button", { name: "Canonical events", exact: true }).click();
  await expect(list).toContainText("Loaded validated canonical events (current view): 2");
  await list.locator("button.show-more").click();
  await expect(list).toContainText("Canonical events unavailable");
  await expect(list).toContainText("Loaded validated canonical events (current view): 2");
  await list.locator("button").first().click();
  await expect(list).toContainText("Loaded validated canonical events (current view): 0");
  await expect(list).toContainText("Retained events: 20");
  await expect(list).toContainText("No canonical events loaded in this view.");
  await expect(list).toContainText("Newest-first retained canonical events.");
  await expect(list).not.toContainText("Canonical events unavailable");
  expect(reads).toBe(3);
  expect(writes).toEqual([]);
});
