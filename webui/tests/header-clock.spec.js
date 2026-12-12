const { test, expect } = require("@playwright/test");

test.use({ timezoneId: "America/Los_Angeles" });

const validStatus = {
  ok: true, state: "ready", time_valid: true, time_source: "ntp",
  time_age_us: 0, time_uncertainty_us: 1000, time_epoch_s: 1704067200,
  time_offset_min: 90, clock_generation: 1, clock_boot_id: 1, degraded: false
};

test("decorative clock preserves controller time and narrow header safety", async ({ page }) => {
  await page.setViewportSize({ width: 320, height: 800 });
  await page.route("**/api/v1/status", route => route.fulfill({ json: validStatus }));
  const aborts = [];
  await page.route("**/api/v1/operations/abort", async route => {
    aborts.push({ method: route.request().method(), body: route.request().postData() });
    await route.fulfill({ status: 503, json: { error: "intercepted" } });
  });
  await page.goto("/#dashboard");

  const icon = page.locator(".header-clock-icon");
  const date = page.locator("#header-date");
  const time = page.locator("#header-time");
  await expect(icon).toBeVisible();
  await expect(icon).toHaveAttribute("aria-hidden", "true");
  await expect(icon).toHaveAttribute("focusable", "false");
  for (const element of [date, time]) {
    expect(await element.evaluate(node => !!node.closest('[aria-hidden="true"]'))).toBe(false);
    await expect(element).toBeVisible();
  }
  await expect(date).toHaveText("01/01/24");
  await expect(time).toHaveText("01:30");
  for (const locale of ["en", "ru"]) {
    await page.evaluate(value => setLocale(value), locale);
    const abort = page.locator("#safety-controls button");
    await expect(abort).toBeInViewport();
    await expect(abort).toBeEnabled();
    expect(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth)).toBe(true);
    await abort.click();
    await expect.poll(() => aborts.length).toBe(locale === "en" ? 1 : 2);
    await expect(abort).toBeEnabled();
    await expect(icon).toBeVisible();
    await expect(date).toHaveText("01/01/24");
    await expect(time).toHaveText("01:30");
  }
  expect(aborts).toEqual([{ method: "POST", body: "{}" }, { method: "POST", body: "{}" }]);
});

test("decorative clock remains visible when controller time is unavailable", async ({ page }) => {
  let unavailable = false;
  await page.route("**/api/v1/status", route => route.fulfill({ json: unavailable ? {
    ...validStatus, time_valid: false, time_source: "unsynced", time_epoch_s: null
  } : validStatus }));
  await page.goto("/#dashboard");
  await expect(page.locator("#header-date")).toHaveText("01/01/24");
  await expect(page.locator("#header-time")).toHaveText("01:30");
  unavailable = true;
  const [request, response] = await Promise.all([
    page.waitForRequest(request => request.url().endsWith("/api/v1/status")),
    page.waitForResponse(response => response.url().endsWith("/api/v1/status")),
    page.evaluate(() => refreshStatusClock())
  ]);
  expect(request.method()).toBe("GET");
  expect(response.status()).toBe(200);
  expect(await response.json()).toMatchObject({ time_valid: false, time_epoch_s: null });
  await expect(page.locator("#header-date")).toHaveText("--/--/--");
  await expect(page.locator("#header-time")).toHaveText("--:--");
  await expect(page.locator(".header-clock-icon")).toBeVisible();
});
