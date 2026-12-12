const { test, expect } = require("@playwright/test");

test("Home budget is exact, qualified and expires without additional reads", async ({ page }) => {
  await page.clock.install();
  let reads = 0;
  let response = { tank_known: true, uncertain: false, spendable_ul: "18446744073709551615" };
  const writes = [];
  page.on("request", request => { if (request.method() !== "GET") writes.push(request.url()); });
  await page.route("**/api/v1/budget", async route => {
    reads++;
    if (response === null) return route.fulfill({ status: 503, body: "offline" });
    return route.fulfill({ json: response });
  });
  await page.goto("/#dashboard");
  const card = page.locator("#status-card");
  await card.getByRole("button", { name: "Refresh water ledger" }).click();
  await expect(card).toContainText("18 446 744 073 709 551.615 ml");
  await expect(card).toContainText("not a measured tank level or permission to water");
  await page.evaluate(() => { setLocale("ru"); renderStatusCard(document.getElementById("status-card"), state.telemetry, state.environment, state.status); });
  await expect(card).toContainText("не измеренный уровень бака или разрешение на полив");
  response = { tank_known: true, uncertain: true, spendable_ul: "1" };
  await page.evaluate(() => loadDashboardBudget());
  await expect(card).toContainText("0.001 ml (неопределённо)");
  response = { tank_known: true, uncertain: false, spendable_ul: "0" };
  await page.evaluate(() => loadDashboardBudget());
  await expect(card).toContainText("0 ml");
  for (const bad of ["01", "18446744073709551616"]) {
    response = { tank_known: true, uncertain: false, spendable_ul: bad };
    await page.evaluate(() => loadDashboardBudget());
    await expect(card.locator(".kv").filter({ hasText: "Доступная вода" })).toContainText("недоступно");
  }
  response = { tank_known: false, uncertain: true, spendable_ul: "0" };
  await page.evaluate(() => loadDashboardBudget());
  await expect(card.locator(".kv").filter({ hasText: "Доступная вода" })).toContainText("недоступно");
  response = { tank_known: true, uncertain: false, spendable_ul: "1000" };
  await page.evaluate(() => loadDashboardBudget());
  const before = reads;
  await page.clock.fastForward(60000);
  await expect(card.locator(".kv").filter({ hasText: "Доступная вода" })).toContainText("недоступно");
  expect(reads).toBe(before);
  response = null;
  await page.evaluate(() => loadDashboardBudget());
  await expect(card.locator(".kv").filter({ hasText: "Доступная вода" })).toContainText("недоступно");
  expect(writes).toEqual([]);
});

test("Home fences budget on lifecycle gaps and requires a deliberate read after return", async ({ page }) => {
  let reads = 0;
  const writes = [];
  page.on("request", request => { if (request.method() !== "GET") writes.push(request.url()); });
  await page.route("**/api/v1/budget", async route => {
    reads++;
    await route.fulfill({ json: { tank_known: true, uncertain: false, spendable_ul: "1000" } });
  });
  await page.goto("/#dashboard");
  const card = page.locator("#status-card");
  const refresh = card.getByRole("button", { name: "Refresh water ledger" });
  await refresh.click();
  await expect(card).toContainText("1 ml");
  let before = reads;
  await page.evaluate(() => { setState({ connected: false, connection: "stale" }); });
  await expect(card.locator(".kv").filter({ hasText: "Spendable water" })).toContainText("unavailable");
  await expect(refresh).toHaveAttribute("aria-disabled", "true");
  await page.evaluate(() => setState({ connected: true, connection: "live" }));
  await expect(refresh).toHaveAttribute("aria-disabled", "false");
  expect(reads).toBe(before);
  await refresh.click();
  await expect(card).toContainText("1 ml");
  before = reads;
  await page.evaluate(() => window.dispatchEvent(new PageTransitionEvent("pagehide", { persisted: true })));
  await expect(card.locator(".kv").filter({ hasText: "Spendable water" })).toContainText("unavailable");
  await page.evaluate(() => window.dispatchEvent(new PageTransitionEvent("pageshow", { persisted: true })));
  await expect(refresh).toHaveAttribute("aria-disabled", "false");
  expect(reads).toBe(before);
  await refresh.click();
  await expect(card).toContainText("1 ml");
  before = reads;
  await page.goto("/#configuration");
  await expect(page.locator("#config-setup-tank")).toHaveAttribute("data-setup-state", "complete");
  expect(reads).toBe(before + 1);
  await page.goto("/#dashboard");
  await expect(card.locator(".kv").filter({ hasText: "Spendable water" })).toContainText("unavailable");
  expect(reads).toBe(before + 1);
  expect(writes).toEqual([]);
});

test("Home bounds a stalled budget read and permits localized retry", async ({ page }) => {
  await page.clock.install();
  let reads = 0, release;
  await page.route("**/api/v1/budget", async route => {
    reads++;
    if (reads === 1) {
      await new Promise(resolve => { release = resolve; });
      return route.fulfill({ json: { tank_known: true, uncertain: false, spendable_ul: "9999" } }).catch(() => {});
    }
    return route.fulfill({ json: { tank_known: true, uncertain: true, spendable_ul: "1" } });
  });
  await page.goto("/#dashboard");
  const card = page.locator("#status-card");
  await card.getByRole("button", { name: "Refresh water ledger" }).click();
  await expect.poll(() => reads).toBe(1);
  await expect(card.getByRole("button", { name: "Refresh water ledger" })).toHaveAttribute("aria-disabled", "true");
  await page.clock.fastForward(60000);
  await expect(card.locator(".kv").filter({ hasText: "Spendable water" })).toContainText("unavailable");
  await page.evaluate(() => { setLocale("ru"); renderStatusCard(document.getElementById("status-card"), state.telemetry, state.environment, state.status); });
  await card.getByRole("button", { name: "Обновить журнал воды" }).click();
  await expect(card).toContainText("0.001 ml (неопределённо)");
  release();
  await expect(card).not.toContainText("9.999 ml");
  expect(reads).toBe(2);
});

test("Home refresh keeps keyboard focus through updates without stealing it later", async ({ page }) => {
  let release, reads = 0;
  await page.route("**/api/v1/budget", async route => {
    reads++;
    await new Promise(resolve => { release = resolve; });
    await route.fulfill({ json: { tank_known: true, uncertain: false, spendable_ul: "1000" } }).catch(() => {});
  });
  await page.goto("/#dashboard");
  const refresh = page.getByRole("button", { name: "Refresh water ledger" });
  await refresh.focus();
  await page.evaluate(() => setState({ connection: state.connection }));
  await expect(refresh).toBeFocused();
  await page.keyboard.press("Enter");
  await expect.poll(() => reads).toBe(1);
  await expect(refresh).toBeFocused();
  await expect(refresh).toHaveAttribute("aria-disabled", "true");
  release();
  await expect(refresh).toHaveAttribute("aria-disabled", "false");
  await expect(refresh).toBeFocused();
  await page.keyboard.press("Enter");
  await expect.poll(() => reads).toBe(2);
  await page.keyboard.press("Tab");
  await expect(refresh).not.toBeFocused();
  await page.locator("#h-dashboard").focus();
  release();
  await expect(refresh).toHaveAttribute("aria-disabled", "false");
  await expect(page.locator("#h-dashboard")).toBeFocused();
  await refresh.focus();
  await page.evaluate(() => { location.hash = "#configuration"; });
  await expect(page.locator("#configuration")).toBeVisible();
  expect(await page.evaluate(() => document.activeElement?.className)).not.toBe("status-budget-refresh");
});

test("Configuration reads its own ledger on navigation and rejects malformed or uncertain replies", async ({ page }) => {
  let budget = { tank_known: true, uncertain: false, spendable_ul: "0" }, reads = 0;
  const writes = [];
  page.on("request", request => { if (request.method() !== "GET") writes.push(request.url()); });
  await page.route("**/api/v1/budget", route => { reads++; return route.fulfill({ json: budget }); });
  await page.goto("/#dashboard");
  await page.getByRole("button", { name: "Refresh water ledger" }).click();
  await expect(page.locator("#status-card")).toContainText("0 ml");
  await page.evaluate(() => { location.hash = "#configuration"; });
  const tank = page.locator("#config-setup-tank");
  await expect(tank).toHaveAttribute("data-setup-state", "complete");
  expect(reads).toBe(2);
  const refresh = page.getByRole("button", { name: "Refresh tank ledger" });
  budget = { tank_known: true, uncertain: false, spendable_ul: "01" };
  await refresh.click();
  await expect(tank).toHaveAttribute("data-setup-state", "unavailable");
  budget = { tank_known: true, uncertain: true, spendable_ul: "18446744073709551615" };
  await refresh.click();
  await expect(tank).toHaveAttribute("data-setup-state", "unavailable");
  budget = { tank_known: false, uncertain: false, spendable_ul: "0" };
  await refresh.click();
  await expect(tank).toHaveAttribute("data-setup-state", "incomplete");
  expect(writes).toEqual([]);
});

test("Configuration time expiry survives budget refresh and follows status evidence", async ({ page }) => {
  await page.clock.install();
  const writes = [];
  page.on("request", request => { if (request.method() !== "GET") writes.push(request.url()); });
  await page.route("**/api/v1/status", route => route.fulfill({ status: 503, body: "offline" }));
  await page.route("**/api/v1/budget", route => route.fulfill({ json: {
    tank_known: true, uncertain: false, spendable_ul: "0" } }));
  await page.goto("/#configuration");
  const time = page.locator("#config-setup-controller-time");
  const tank = page.locator("#config-setup-tank");
  await expect(tank).toHaveAttribute("data-setup-state", "complete");
  await page.evaluate(() => recordStatus({ time_valid: true, time_epoch_s: 1700000000, time_offset_min: 0 }));
  await expect(time).toHaveAttribute("data-setup-state", "complete");
  await page.clock.fastForward(60000);
  await expect(time).toHaveAttribute("data-setup-state", "unavailable");
  await page.getByRole("button", { name: "Refresh tank ledger" }).click();
  await expect(tank).toHaveAttribute("data-setup-state", "complete");
  await expect(time).toHaveAttribute("data-setup-state", "unavailable");
  await expect(page.locator("#config-setup .config-setup-disarmed")).toBeVisible();
  await page.evaluate(() => recordStatus({ time_valid: false }));
  await expect(time).toHaveAttribute("data-setup-state", "incomplete");
  await page.evaluate(() => recordStatus({ time_valid: true, time_epoch_s: 1700000000, time_offset_min: 0 }));
  await expect(time).toHaveAttribute("data-setup-state", "complete");
  await page.evaluate(() => window.dispatchEvent(new PageTransitionEvent("pagehide", { persisted: true })));
  await expect(time).toHaveAttribute("data-setup-state", "unavailable");
  await page.evaluate(() => recordStatus({ time_valid: true, time_epoch_s: 1700000000, time_offset_min: 0 }));
  expect(await page.evaluate(() => configurationTimeExpiry)).toBeNull();
  await page.evaluate(() => { location.hash = "#dashboard"; });
  await expect(page.locator("#dashboard")).toBeVisible();
  expect(await page.evaluate(() => configurationTimeExpiry)).toBeNull();
  expect(writes).toEqual([]);
});

test("Configuration resume rejects pre-suspension status reads until a new request succeeds", async ({ page }) => {
  await page.clock.install();
  let hold = false;
  const pending = [], writes = [];
  page.on("request", request => { if (request.method() !== "GET") writes.push(request.url()); });
  await page.route("**/api/v1/budget", route => route.fulfill({ json: {
    tank_known: true, uncertain: false, spendable_ul: "0" } }));
  await page.route("**/api/v1/status", async route => {
    if (!hold) return route.fulfill({ status: 503, body: "offline" });
    await new Promise(resolve => pending.push(resolve));
    return route.fulfill({ json: { time_valid: true, time_epoch_s: 1700000000, time_offset_min: 0 } }).catch(() => {});
  });
  await page.goto("/#configuration");
  const time = page.locator("#config-setup-controller-time");
  await expect(page.locator("#config-setup-tank")).toHaveAttribute("data-setup-state", "complete");
  await page.evaluate(() => recordStatus({ time_valid: true, time_epoch_s: 1700000000, time_offset_min: 0 }));
  await expect(time).toHaveAttribute("data-setup-state", "complete");
  hold = true;
  await page.evaluate(() => { refreshStatusClock(); });
  await expect.poll(() => pending.length).toBe(1);
  await page.evaluate(() => {
    window.dispatchEvent(new PageTransitionEvent("pagehide", { persisted: true }));
    window.dispatchEvent(new PageTransitionEvent("pageshow", { persisted: true }));
  });
  await expect.poll(() => pending.length).toBe(2);
  await expect(time).toHaveAttribute("data-setup-state", "unavailable");
  pending[0]();
  await expect(time).toHaveAttribute("data-setup-state", "unavailable");
  pending[1]();
  await expect(time).toHaveAttribute("data-setup-state", "complete");
  await page.evaluate(() => { location.hash = "#dashboard"; });
  await expect(page.locator("#dashboard")).toBeVisible();
  expect(await page.evaluate(() => configurationTimeExpiry)).toBeNull();
  expect(writes).toEqual([]);
});

for (const outcome of ["held", "failed"]) {
  test(`Configuration keeps resume fence on route re-entry with ${outcome} status`, async ({ page }) => {
    await page.clock.install();
    let hold = false;
    const pending = [], writes = [];
    page.on("request", request => { if (request.method() !== "GET") writes.push(request.url()); });
    await page.route("**/api/v1/budget", route => route.fulfill({ json: {
      tank_known: true, uncertain: false, spendable_ul: "0" } }));
    await page.route("**/api/v1/status", async route => {
      if (!hold) return route.fulfill({ status: 503, body: "offline" });
      const ok = await new Promise(resolve => pending.push(resolve));
      return route.fulfill(ok ? { json: { time_valid: true, time_epoch_s: 1700000000, time_offset_min: 0 } }
        : { status: 503, body: "offline" }).catch(() => {});
    });
    await page.goto("/#configuration");
    const time = page.locator("#config-setup-controller-time");
    await expect(page.locator("#config-setup-tank")).toHaveAttribute("data-setup-state", "complete");
    await page.evaluate(() => recordStatus({ time_valid: true, time_epoch_s: 1700000000, time_offset_min: 0 }));
    await expect(time).toHaveAttribute("data-setup-state", "complete");
    hold = true;
    await page.evaluate(() => {
      window.dispatchEvent(new PageTransitionEvent("pagehide", { persisted: true }));
      window.dispatchEvent(new PageTransitionEvent("pageshow", { persisted: true }));
    });
    await expect.poll(() => pending.length).toBe(1);
    if (outcome === "failed") { pending[0](false); await page.waitForTimeout(50); }
    await page.evaluate(() => { location.hash = "#control"; });
    await expect(page.locator("#control")).toBeVisible();
    await page.evaluate(() => { location.hash = "#configuration"; });
    await expect(time).toHaveAttribute("data-setup-state", "unavailable");
    if (outcome === "held") { pending[0](false); await page.waitForTimeout(50); }
    await expect(time).toHaveAttribute("data-setup-state", "unavailable");
    const previous = pending.length;
    await page.evaluate(() => { refreshStatusClock(); });
    await expect.poll(() => pending.length).toBeGreaterThan(previous);
    pending.at(-1)(true);
    await expect(time).toHaveAttribute("data-setup-state", "complete");
    expect(writes).toEqual([]);
  });
}

for (const outcome of ["held", "failed"]) {
  test(`Configuration fences status after inactive-route suspension with ${outcome} read`, async ({ page }) => {
    await page.clock.install();
    let hold = false;
    const pending = [], writes = [];
    page.on("request", request => { if (request.method() !== "GET") writes.push(request.url()); });
    await page.route("**/api/v1/budget", route => route.fulfill({ json: {
      tank_known: true, uncertain: false, spendable_ul: "0" } }));
    await page.route("**/api/v1/status", async route => {
      if (!hold) return route.fulfill({ status: 503, body: "offline" });
      const ok = await new Promise(resolve => pending.push(resolve));
      return route.fulfill(ok ? { json: { time_valid: true, time_epoch_s: 1700000000, time_offset_min: 0 } }
        : { status: 503, body: "offline" }).catch(() => {});
    });
    await page.goto("/#control");
    await page.evaluate(() => recordStatus({ time_valid: true, time_epoch_s: 1700000000, time_offset_min: 0 }));
    hold = true;
    await page.evaluate(() => { refreshStatusClock(); });
    await expect.poll(() => pending.length).toBe(1);
    await page.evaluate(() => {
      window.dispatchEvent(new PageTransitionEvent("pagehide", { persisted: true }));
      window.dispatchEvent(new PageTransitionEvent("pageshow", { persisted: true }));
    });
    await page.waitForTimeout(50);
    expect(pending.length).toBe(1);
    await page.evaluate(() => { refreshStatusClock(); });
    await expect.poll(() => pending.length).toBe(2);
    if (outcome === "failed") { pending[1](false); await page.waitForTimeout(50); }
    await page.evaluate(() => { location.hash = "#configuration"; });
    const time = page.locator("#config-setup-controller-time");
    await expect(time).toHaveAttribute("data-setup-state", "unavailable");
    pending[0](true);
    await page.waitForTimeout(50);
    await expect(time).toHaveAttribute("data-setup-state", "unavailable");
    if (outcome === "held") { pending[1](false); await page.waitForTimeout(50); }
    await expect(time).toHaveAttribute("data-setup-state", "unavailable");
    await page.evaluate(() => { refreshStatusClock(); });
    await expect.poll(() => pending.length).toBe(3);
    pending[2](true);
    await expect(time).toHaveAttribute("data-setup-state", "complete");
    await page.evaluate(() => { location.hash = "#control"; });
    await expect(page.locator("#control")).toBeVisible();
    expect(await page.evaluate(() => configurationTimeExpiry)).toBeNull();
    expect(writes).toEqual([]);
  });
}

test("Home retains last-known events through simulated BFCache restore and failed refresh", async ({ page }) => {
  let reads = 0;
  let release;
  const writes = [];
  page.on("request", request => {
    if (!["GET", "HEAD", "OPTIONS"].includes(request.method())) writes.push(request.url());
  });
  await page.route("**/api/v1/history/events?**", async route => {
    reads++;
    if (reads === 2) {
      await new Promise(resolve => { release = resolve; });
      return route.fulfill({ status: 503, body: "unavailable" });
    }
    const entries = reads === 1 ? [{ event_id: "1", event_type: "fault_raised", severity: "error",
      source: "wc", code: "kept-event", time_us: "1", time_basis: "owner_monotonic_us_not_utc" }] : [];
    return route.fulfill({ json: { entries, retained: entries.length, truncated: false,
      complete: false, next_cursor: null } });
  });
  await page.goto("/#dashboard");
  const events = page.locator("#event-list");
  await expect(events).toContainText("kept-event");
  await page.evaluate(() => {
    setLocale("ru");
    window.dispatchEvent(new PageTransitionEvent("pagehide", { persisted: true }));
    window.dispatchEvent(new PageTransitionEvent("pageshow", { persisted: true }));
  });
  const marker = events.getByRole("status");
  await expect(marker).toContainText("Последние известные события");
  await expect(events).toContainText("kept-event");
  await expect.poll(() => reads).toBe(2);
  await page.evaluate(() => setLocale("en"));
  await expect(marker).toContainText("Last-known events");
  await expect(events).toContainText("Owner-monotonic time");
  await page.evaluate(() => setLocale("ru"));
  await expect(marker).toContainText("Последние известные события");
  await expect(events).toContainText("Монотонное время владельца");
  await expect(events).toContainText("kept-event");
  release();
  await expect(marker).toBeVisible();
  await page.evaluate(() => loadDashboardEvents());
  await expect(events).not.toContainText("kept-event");
  await expect(events.getByRole("status")).toHaveCount(0);
  await expect(events).toContainText("нет сохранённых");
  expect(reads).toBe(3);
  expect(writes).toEqual([]);
});

test("Home marks a visible event page stale at its receipt deadline without polling", async ({ page }) => {
  await page.clock.install();
  let reads = 0;
  await page.route("**/api/v1/history/events?**", async route => {
    reads++;
    const entries = [{ event_id: "1", event_type: "fault_raised", severity: "error",
      source: "wc", code: "retained-event", time_us: "1", time_basis: "owner_monotonic_us_not_utc" }];
    await route.fulfill({ json: { entries, retained: 1, truncated: false, complete: false, next_cursor: null } });
  });
  await page.goto("/#dashboard");
  const events = page.locator("#event-list");
  await expect(events).toContainText("retained-event");
  await expect(events.getByRole("status")).toHaveCount(0);
  await page.clock.fastForward(60000);
  await expect(events.getByRole("status")).toContainText("Last-known events");
  await expect(events).toContainText("retained-event");
  expect(reads).toBe(1);
  await events.getByRole("button", { name: "Refresh events" }).click();
  await expect.poll(() => reads).toBe(2);
  await expect(events.getByRole("status")).toHaveCount(0);
});

test("Home unavailable retry disables during a hung read and recovers after timeout", async ({ page }) => {
  await page.clock.install();
  let reads = 0;
  let release;
  await page.route("**/api/v1/history/events?**", async route => {
    reads++;
    if (reads === 1) return route.fulfill({ status: 503, body: "offline" });
    if (reads === 2) {
      await new Promise(resolve => { release = resolve; });
      return route.abort().catch(() => {});
    }
    return route.fulfill({ json: { entries: [], retained: 0, truncated: false, complete: false, next_cursor: null } });
  });
  await page.goto("/#dashboard");
  const events = page.locator("#event-list");
  const retry = events.getByRole("button", { name: "Refresh events" });
  await retry.click();
  await expect.poll(() => reads).toBe(2);
  await expect(retry).toBeDisabled();
  await page.evaluate(() => setLocale("ru"));
  await expect(events.getByRole("button", { name: "Обновить события" })).toBeDisabled();
  await page.clock.fastForward(60000);
  const restored = events.getByRole("button", { name: "Обновить события" });
  await expect(restored).toBeEnabled();
  await restored.click();
  await expect.poll(() => reads).toBe(3);
  await expect(events).toContainText("нет сохранённых");
  release();
});
