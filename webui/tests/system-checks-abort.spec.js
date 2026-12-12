const { test, expect } = require("@playwright/test");

for (const scenario of ["pending", "completed", "navigation", "running"]) {
  test(`System Checks fences mocked ABORT: ${scenario}`, async ({ page }) => {
    const writes = [];
    let ownerReads = 0, releaseOwner, ownerArrived, releaseAbort, abortArrived;
    const ownerPending = new Promise(resolve => { releaseOwner = resolve; });
    const ownerReceived = new Promise(resolve => { ownerArrived = resolve; });
    const abortPending = new Promise(resolve => { releaseAbort = resolve; });
    const abortReceived = new Promise(resolve => { abortArrived = resolve; });
    await page.route("**/*", async route => {
      const request = route.request(), path = new URL(request.url()).pathname;
      if (!["GET", "HEAD", "OPTIONS"].includes(request.method())) {
        writes.push(path);
        if (path === "/api/v1/operations/abort") {
          abortArrived(); await abortPending;
          return route.fulfill({ json: { abort_requested: true, completion: "pending", control_suspended: true,
            recovery_required: false, recovery_commands_pending: true, durable_result: 0, ready: false, durable: true } });
        }
        return route.fulfill({ status: 503, json: { error: "intercepted" } });
      }
      if (path === "/api/v1/check-runs") return route.fulfill({ json: {
        run_id: 1, status: scenario === "running" ? "running" : "idle", planned: [], results: []
      } });
      if (path === "/api/v1/config/owner") {
        ownerReads++;
        if (ownerReads === 2 && scenario !== "running") { ownerArrived(); await ownerPending; }
        return route.fulfill({ json: { attached: false, available: false, durable: false } }).catch(() => {});
      }
      return route.continue();
    });
    await page.goto("/#system-checks");
    const start = page.getByRole("button", { name: "Confirm and run reviewed checks" });
    await page.getByRole("button", { name: "Minimal", exact: true }).click();
    await page.getByRole("button", { name: "Review selected checks" }).click();
    if (scenario === "running") {
      await expect(start).toBeDisabled();
      expect(writes).toEqual([]);
      return;
    }
    await start.click(); await ownerReceived;
    const abort = page.locator("#safety-controls button");
    await abort.click(); await abortReceived;
    if (scenario === "completed") { releaseAbort(); await expect(abort).toBeEnabled(); }
    if (scenario === "navigation") {
      await page.evaluate(() => { location.hash = "#dashboard"; });
      await expect(page.locator("#dashboard")).toBeVisible();
    }
    releaseOwner();
    if (scenario !== "navigation") {
      await expect(start).toBeDisabled();
      if (scenario === "pending") { releaseAbort(); await expect(abort).toBeEnabled(); }
      await expect(start).toBeDisabled();
      const review = page.getByRole("button", { name: "Review selected checks" });
      await expect(review).toBeEnabled();
      await review.click();
      await expect(start).toBeEnabled();
    } else releaseAbort();
    await expect.poll(() => writes.length).toBe(1);
    expect(writes).toEqual(["/api/v1/operations/abort"]);
  });
}

for (const scenario of ["error", "malformed", "timeout", "expiry", "hidden"]) {
  test(`System Checks requires a fresh report: ${scenario}`, async ({ page }) => {
    const writes = [];
    let reads = 0, release;
    const held = new Promise(resolve => { release = resolve; });
    await page.route("**/*", async route => {
      const request = route.request(), path = new URL(request.url()).pathname;
      if (!["GET", "HEAD", "OPTIONS"].includes(request.method())) {
        writes.push(path); return route.fulfill({ status: 503, json: { error: "intercepted" } });
      }
      if (path === "/api/v1/config/owner") return route.fulfill({ json: { attached: false, available: false, durable: false } });
      if (path === "/api/v1/check-runs") {
        reads++;
        if (reads === 2 && scenario === "error") return route.fulfill({ status: 503, json: { error: "offline" } });
        if (reads === 2 && scenario === "malformed") return route.fulfill({ json: {} });
        if (reads === 2 && scenario === "timeout") await held;
        return route.fulfill({ json: { run_id: 1, status: "idle", planned: [], results: [] } }).catch(() => {});
      }
      return route.continue();
    });
    await page.goto("/#system-checks");
    const review = page.getByRole("button", { name: "Review selected checks" });
    const start = page.getByRole("button", { name: "Confirm and run reviewed checks" });
    const refresh = page.getByRole("button", { name: "Refresh check report" });
    await page.getByRole("button", { name: "Minimal", exact: true }).click();
    await review.click(); await expect(start).toBeEnabled();
    if (["error", "malformed", "timeout"].includes(scenario)) {
      await refresh.click();
      await expect(review).toBeDisabled();
      await expect(refresh).toBeEnabled({ timeout: 5000 });
      if (scenario === "timeout") release();
    } else if (scenario === "expiry") {
      await expect(review).toBeDisabled({ timeout: 8000 });
    } else {
      await page.evaluate(() => {
        Object.defineProperty(document, "hidden", { configurable: true, value: true });
        document.dispatchEvent(new Event("visibilitychange"));
        Object.defineProperty(document, "hidden", { configurable: true, value: false });
        document.dispatchEvent(new Event("visibilitychange"));
      });
    }
    await expect(review).toBeDisabled(); await expect(start).toBeDisabled();
    expect(writes).toEqual([]);
    await refresh.click(); await expect(review).toBeEnabled(); await expect(start).toBeDisabled();
    await review.click(); await expect(start).toBeEnabled();
    expect(writes).toEqual([]);
  });
}

for (const scenario of ["initial-hidden", "initial-inflight", "refresh-hidden", "refresh-inflight", "hide-after-read"]) {
  test(`System Checks cancellation requires visible running report: ${scenario}`, async ({ page }) => {
    const writes = [], running = { run_id: 7, status: "running", planned: [1, 2],
      results: [{ id: 1, pass: true, skipped: false, supported: true }] };
    let reads = 0, release, arrived;
    const held = new Promise(resolve => { release = resolve; });
    const received = new Promise(resolve => { arrived = resolve; });
    await page.addInitScript(hidden => {
      window.checkTestHidden = hidden;
      Object.defineProperty(document, "hidden", { configurable: true, get: () => window.checkTestHidden });
    }, scenario === "initial-hidden");
    await page.route("**/*", async route => {
      const request = route.request(), path = new URL(request.url()).pathname;
      if (!["GET", "HEAD", "OPTIONS"].includes(request.method())) {
        writes.push(path); return route.fulfill({ status: 503, json: { error: "intercepted" } });
      }
      if (path === "/api/v1/config/owner") return route.fulfill({ json: { attached: false, available: false, durable: false } });
      if (path === "/api/v1/check-runs") {
        reads++;
        if ((scenario === "initial-inflight" && reads === 1) ||
            (["refresh-hidden", "refresh-inflight"].includes(scenario) && reads === 2)) {
          arrived(); await held;
        }
        return route.fulfill({ json: running }).catch(() => {});
      }
      return route.continue();
    });
    const visibility = hidden => page.evaluate(value => {
      window.checkTestHidden = value; document.dispatchEvent(new Event("visibilitychange"));
    }, hidden);
    await page.goto("/#system-checks");
    if (scenario === "initial-inflight") {
      await received; await visibility(true); await visibility(false); release();
    }
    const cancel = page.getByRole("button", { name: "Cancel run" });
    const refresh = page.getByRole("button", { name: "Refresh check report" });
    await expect(cancel).toBeVisible();
    if (scenario === "initial-hidden") await visibility(false);
    if (scenario === "hide-after-read") { await expect(cancel).toBeEnabled(); await visibility(true); await visibility(false); }
    if (["refresh-hidden", "refresh-inflight"].includes(scenario)) {
      await expect(cancel).toBeEnabled();
      if (scenario === "refresh-hidden") await visibility(true);
      await refresh.click(); await received;
      if (scenario === "refresh-inflight") await visibility(true);
      await visibility(false); release(); await expect(refresh).toBeEnabled();
    }
    await expect(cancel).toBeDisabled();
    await cancel.evaluate(button => button.click());
    expect(writes).toEqual([]);
    await refresh.click(); await expect(cancel).toBeEnabled();
    expect(writes).toEqual([]);
  });
}
