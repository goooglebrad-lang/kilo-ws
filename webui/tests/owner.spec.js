const { test, expect } = require("@playwright/test");

/* Commissioned-owner browser fixture (disarmed). Runs against an isolated,
 * freshly provisioned host-fram owner (see playwright.owner.config.js). This is
 * a test commissioning model: it proves the owner views render against the real
 * service, not installed-hardware or physical qualification. */

test.describe("commissioned owner (disarmed) renders owner views", () => {
  test("keyboard export exposes validated synthetic multipage scope and clears on refresh", async ({ page }) => {
    const authority = "a".repeat(32), generation = "1".repeat(64);
    let release;
    const gate = new Promise(resolve => { release = resolve; });
    await page.route("**/api/v1/operations/history?*", async route => {
      const query = new URL(route.request().url()).searchParams, offset = Number(query.get("offset"));
      if (query.has("generation") && offset === 4) await gate;
      const entries = Array.from({ length: Math.min(4, 6 - offset) }, (_, index) => ({
        id: String(20 - offset - index), zone_id: "9007199254740993", phase: 10, outcome: 4, trigger: 2,
        rejection: 0, effective_revision: "1", isolation_quality: 0, requested_ul: "10", reserved_ul: "10",
        common_meter_ul: null, estimated_destination_ul: null, uncertain_ul: null,
        accepted_us: "10", started_us: null, finished_us: null }));
      await route.fulfill({ json: { source: "owner", read_only: true, complete_history: false,
        coverage: "recent_owner_projection", authority, generation, total_projected: 6, offset,
        retained_highwater_id: "20", entries, next_offset: offset === 0 ? 4 : null } });
    });
    await page.goto("/#history");
    const review = page.getByRole("button", { name: "Review operations export scope" });
    const requests = [];
    page.on("request", request => { if (request.url().includes("/operations/history?") && request.url().includes("generation=")) requests.push(request.url()); });
    await expect(review).toBeEnabled(); await review.focus(); await page.keyboard.press("Enter");
    const scope = page.locator("#owner-history-export-scope"), status = page.locator("#owner-history-export-status");
    await expect(scope).toBeVisible(); expect(requests).toEqual([]);
    await expect(scope).toContainText("No accepted-time range is applied");
    const zone = page.locator("#owner-history-filter-zone");
    await zone.focus(); await page.keyboard.type("2"); await page.keyboard.press("Tab");
    await expect(status).toContainText("Export cancelled"); await expect(scope).toBeHidden();
    expect(requests).toEqual([]);
    await review.focus(); await page.keyboard.press("Enter");
    await expect(scope).toBeVisible();
    const prepare = page.getByRole("button", { name: "Prepare recent JSON" });
    await prepare.focus(); await page.keyboard.press("Enter");
    await expect(status).toHaveAttribute("role", "status");
    await expect(status).toBeFocused();
    await expect(status).toContainText("4 / 6 records validated");
    for (const text of [authority, generation, "Matching count: 6", "not UTC", "not complete history"])
      await expect(scope).toContainText(text);
    await expect(page.getByRole("link", { name: "Download prepared recent-operation snapshot" })).toHaveCount(0);
    release();
    const download = page.getByRole("link", { name: "Download prepared recent-operation snapshot" });
    await expect(download).toBeVisible();
    await expect(download).toBeFocused();
    const refresh = page.getByRole("button", { name: "Refresh retained history" });
    await refresh.focus(); await page.keyboard.press("Enter");
    await expect(download).toHaveCount(0); await expect(scope).toBeEmpty(); await expect(status).toBeEmpty();
  });
  for (const outcome of ["failure", "moved", "navigation"]) {
    test("export keyboard focus respects " + outcome + " during delayed preparation", async ({ page }) => {
      let release, arrived;
      const gate = new Promise(resolve => { release = resolve; });
      const requested = new Promise(resolve => { arrived = resolve; });
      await page.route("**/api/v1/operations/history?*", async route => {
        const query = new URL(route.request().url()).searchParams;
        if (!query.has("generation")) return route.continue();
        arrived(); await gate;
        if (outcome === "failure") await route.fulfill({ status: 409, json: { error: "snapshot_changed" } });
        else await route.continue().catch(() => {});
      });
      await page.goto("/#history");
      const review = page.getByRole("button", { name: "Review operations export scope" });
      await expect(review).toBeEnabled(); await review.focus(); await page.keyboard.press("Enter");
      const prepare = page.getByRole("button", { name: "Prepare recent JSON" });
      await prepare.focus(); await page.keyboard.press("Enter"); await requested;
      const status = page.locator("#owner-history-export-status"); await expect(status).toBeFocused();
      if (outcome === "moved") await page.locator("#owner-history-lookup-id").focus();
      if (outcome === "navigation") {
        await page.locator("a.brand").focus(); await page.keyboard.press("Enter");
        await expect(page).toHaveURL(/#dashboard$/);
        await page.locator("a.brand").focus();
        await expect(page.locator("a.brand")).toBeFocused();
      }
      release();
      if (outcome === "failure") {
        await expect(status).toContainText("Export conflict"); await expect(status).toBeFocused();
      } else if (outcome === "moved") {
        await expect(page.getByRole("link", { name: "Download prepared recent-operation snapshot" })).toBeVisible();
        await expect(page.locator("#owner-history-lookup-id")).toBeFocused();
      } else await expect(page.locator("a.brand")).toBeFocused();
    });
  }
  test("native select events cannot reopen export review during pending Apply", async ({ page }) => {
    let release, arrived;
    const gate = new Promise(resolve => { release = resolve; });
    const requested = new Promise(resolve => { arrived = resolve; });
    await page.route("**/api/v1/operations/history?*", async route => {
      const query = new URL(route.request().url()).searchParams;
      if (query.get("zone_id") === "2" && !query.has("generation")) { arrived(); await gate; }
      await route.continue();
    });
    await page.goto("/#history");
    const review = page.getByRole("button", { name: "Review operations export scope" });
    await expect(review).toBeEnabled(); await review.click();
    await page.locator("#owner-history-filter-zone").fill("2");
    await page.getByRole("button", { name: "Apply operation filters" }).click(); await requested;
    const select = page.locator("#owner-history-filter-trigger");
    await select.evaluate(element => {
      window.exportSelectEvents = [];
      for (const type of ["input", "change"]) element.addEventListener(type, () => window.exportSelectEvents.push(type));
    });
    await select.selectOption("2");
    expect(await page.evaluate(() => window.exportSelectEvents)).toEqual(["input", "change"]);
    await expect(review).toBeDisabled();
    await expect(page.locator("#owner-history-export-scope")).toBeEmpty();
    release();
    await expect(review).toBeEnabled(); await review.click();
    await expect(page.locator("#owner-history-export-scope")).toContainText("Zone ID (exact decimal)=2");
    await expect(page.locator("#owner-history-export-scope")).toContainText("Trigger=Any");
  });
  test("Logs opens scoped owner Operations without mutations", async ({ page }) => {
    const writes = [];
    page.on("request", request => { if (!["GET", "HEAD", "OPTIONS"].includes(request.method())) writes.push(request.url()); });
    await page.goto("/?other=keep&history_op_zone_id=3#logs");
    await page.getByRole("link", { name: "History Operations: filters and export" }).click();
    await expect(page).toHaveURL(/\?other=keep&history_op_zone_id=3#history$/);
    await expect(page.getByText("Recent owner operations")).toBeVisible();
    await expect(page.locator("#owner-history-filter-zone")).toHaveValue("3");
    await expect(page.getByText("No matching records in the bounded recent projection", { exact: false })).toBeVisible();
    await expect(page.locator('#safety-controls button', { hasText: "ABORT ALL" })).toBeVisible();
    expect(writes).toEqual([]);
  });
  test("filtered older and empty snapshots survive Logs handoff and traversal", async ({ page }) => {
    const writes = [];
    page.on("request", r => { if (!["GET", "HEAD", "OPTIONS"].includes(r.method())) writes.push(r.url()); });
    await page.route("**/api/v1/operations/history?*", async route => {
      const url = new URL(route.request().url()), zone = url.searchParams.get("zone_id");
      if (zone !== "1" && zone !== "2") return route.continue();
      const response = await route.fetch(), data = await response.json();
      const entries = zone === "1" ? [{ id: "19", zone_id: "1", phase: 10, outcome: 4, trigger: 2,
        rejection: 0, effective_revision: "1", isolation_quality: 0, requested_ul: "10", reserved_ul: "10",
        common_meter_ul: null, estimated_destination_ul: null, uncertain_ul: null,
        accepted_us: "10", started_us: null, finished_us: null }] : [];
      Object.assign(data, { retained_highwater_id: "20", total_projected: entries.length, entries, next_offset: null });
      Object.assign(data.scan, { scanned: 2, matched: entries.length });
      await route.fulfill({ response, json: data });
    });
    await page.goto("/?other=keep&history_op_zone_id=1#logs");
    await page.getByRole("link", { name: "History Operations: filters and export" }).click();
    const operations = page.locator("#history-content .panel").first();
    await expect(operations.locator("tbody tr").first().locator("td").first()).toHaveText("19");
    await page.locator("#owner-history-filter-zone").fill("2");
    await page.getByRole("button", { name: "Apply operation filters" }).click();
    await expect(operations).toContainText("No matching records in the bounded recent projection");
    await page.goBack();
    await expect(page).toHaveURL(/\?other=keep&history_op_zone_id=1#history$/);
    await expect(operations.locator("tbody tr").first().locator("td").first()).toHaveText("19");
    await page.goForward();
    await expect(operations).toContainText("No matching records in the bounded recent projection");
    expect(writes).toEqual([]);
  });
  test("control shows the owner clean-run lifecycle and global abort", async ({ page }) => {
    await page.goto("/#control");
    await expect(page.getByText("Owner clean-run lifecycle")).toBeAttached();
    await expect(page.getByRole("button", { name: "Read clean-run state" })).toBeAttached();
    await expect(page.locator('#safety-controls button', { hasText: "ABORT ALL" })).toBeAttached();
  });

  test("configuration shows the read-only owner zone notice", async ({ page }) => {
    await page.goto("/#configuration");
    await expect(page.getByText("Owner configuration is read-only here")).toBeAttached();
  });

  test("watering shows the owner manual operations entry", async ({ page }) => {
    await page.goto("/#watering");
    await expect(page.getByLabel("Commissioned zone")).toBeAttached();
    await expect(page.getByRole("button", { name: "Start now", exact: true })).toBeAttached();
  });

  test("header clock renders the authoritative controller time", async ({ page }) => {
    await page.goto("/#dashboard");
    await expect(page.locator("#header-date")).toHaveText(/^\d{2}\/\d{2}\/\d{2}$/);
    await expect(page.locator("#header-time")).toHaveText(/^\d{2}:\d{2}$/);
  });

  test("configuration shows the readiness-gated arming review", async ({ page }) => {
    await page.goto("/#configuration");
    await expect(page.getByRole("heading", { name: "Arming review", exact: true })).toBeAttached();
    await expect(page.getByRole("button", { name: "Arm this revision" })).toBeAttached();
  });
});
