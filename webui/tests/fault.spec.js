const { test, expect } = require("@playwright/test");

/* Faulted uncommissioned fixture: the topology carries device RS-485 faults, so
 * Diagnostics renders a non-empty fault list. This is a host/browser fault-state
 * check, not a physical-fault or safety qualification. */

test.describe("faulted uncommissioned fixture", () => {
  test("diagnostics renders the reported device faults", async ({ page }) => {
    await page.goto("/#diagnostics");
    await expect(page.locator("#diagnostics-content")).toBeAttached();
    await expect(page.getByText(/RS-?485/i).first()).toBeAttached();
  });

  test("ambiguous acknowledgment stays visible and cannot be replayed after navigation", async ({ page }) => {
    let posts = 0;
    await page.route("**/api/v1/network", route => route.fulfill({ json: {
      bus: "fault", wc_faults: ["rs485"], pc_count: 0, vc_count: 0, pcs: [], vcs: [] } }));
    await page.route("**/api/v1/diagnostics/fault-acks", route => route.fulfill({ json: { acks: posts ?
      [{ source: "wc", code: "rs485", acked_us: "123" }] : [] } }));
    await page.route("**/api/v1/diagnostics/fault-acks/ack", route => {
      posts++; return route.fulfill({ json: { ok: false } });
    });
    await page.goto("/#diagnostics");
    const fault = page.locator("#diagnostics-content li").filter({ hasText: "rs485" }).last();
    await fault.getByRole("button", { name: "Acknowledge" }).click();
    await expect(fault).toContainText("Previous request outcome unknown");
    await expect(fault).toContainText("Stored acknowledgment for this key (not proof for this occurrence)");
    await expect(fault).toContainText(/Device identity:.*\s—\sStored acknowledgment for this key/);
    await expect(fault).toContainText("Acknowledgment response unavailable or invalid; outcome unconfirmed");
    await expect(fault.getByRole("button")).toHaveCount(0);
    await page.evaluate(() => { location.hash = "#dashboard"; });
    await page.evaluate(() => { location.hash = "#diagnostics"; });
    await expect(page.getByText(/Previous request outcome unknown/)).toBeVisible();
    expect(posts).toBe(1);
  });
});
