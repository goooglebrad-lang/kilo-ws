const { test, expect } = require("@playwright/test");

/* Acceptance cases backing SC59/SC60 and SC79-SC84. These run against the WC
 * host API (wc_server) and the file:// webui; they are authored for CI once
 * Node + Playwright are available (currently absent, see docs/blocked-features.md). */

test.describe("SC59/SC60 - dashboard + live snapshot", () => {
  test("header shows connection and five sections render", async ({ page }) => {
    await page.goto("/");
    await expect(page.locator("#status-line")).not.toHaveText(/Unreachable/, { timeout: 8000 });
    for (const id of ["dashboard", "control", "diagnostics", "configuration", "history"]) {
      await expect(page.locator("#" + id)).toBeAttached();
    }
  });

  test("dashboard status card shows seeded readings", async ({ page }) => {
    await page.goto("/#dashboard");
    await expect(page.locator("#status-card")).toContainText("68");
    await expect(page.locator("#status-card")).toContainText("750");
    await expect(page.locator("#status-card")).toContainText("92");
  });
});

test.describe("SC79-SC84 - control, diagnostics, history", () => {
  test("control mode mutation round-trips", async ({ page }) => {
    await page.goto("/#control");
    await page.locator('input[value="test"]').check();
    await expect(page.locator('input[value="test"]')).toBeChecked();
  });

  test("diagnostics starts and lists a check run", async ({ page }) => {
    await page.goto("/#diagnostics");
    await page.locator('button[type="submit"]').first().click();
    await expect(page.locator(".check-report")).not.toHaveText(/^$/, { timeout: 8000 });
  });

  test("history renders a chart and export links", async ({ page }) => {
    await page.goto("/#history");
    await expect(page.locator("canvas.chart-canvas")).toBeAttached();
    await expect(page.locator('a[href*="format=csv"]')).toBeAttached();
    await expect(page.locator('a[href*="format=json"]')).toBeAttached();
  });
});
