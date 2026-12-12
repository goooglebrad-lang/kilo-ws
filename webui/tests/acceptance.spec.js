const { test, expect } = require("@playwright/test");

test("Diagnostics qualifies VC telemetry without writes", async ({ page }) => {
  const writes = [];
  let failTelemetry = false;
  page.on("request", request => { if (!['GET', 'HEAD', 'OPTIONS'].includes(request.method())) writes.push(request.url()); });
  await page.route("**/api/v1/telemetry/devices", route => failTelemetry ? route.fulfill({ status: 503 }) : route.fulfill({ json: { devices: [
    { serial: "VC-online", online: true, valid: { light: true, temp: true, moisture: true }, light_lux: 12, temp_mc: 23000, moisture_pct: 45 },
    { serial: "VC-offline", online: false, valid: { light: true, temp: true, moisture: true }, light_lux: 987, temp_mc: 99000, moisture_pct: 98 },
  ] } }));
  await page.goto("/#diagnostics");
  const panel = page.locator(".panel").filter({ has: page.getByRole("heading", { name: "Sensor readings" }) });
  await expect(panel).toContainText("VC-online — online — Light: 12 lx — Temp: 23.00 °C — Moisture: 45%");
  await expect(panel).toContainText("VC-offline — offline — Light: unavailable");
  await expect(panel).not.toContainText("987");
  await expect(panel).toContainText("Source timestamp and measurement freshness unavailable");
  failTelemetry = true;
  await panel.getByRole("button", { name: "Refresh sensor readings" }).click();
  await expect(panel).not.toContainText("VC-online");
  await expect(panel).toContainText("unavailable");
  expect(writes).toEqual([]);
});

test("Wi-Fi paste rejects multiline plaintext before Chromium sanitizes it", async ({ page, context }) => {
  await context.grantPermissions(["clipboard-read", "clipboard-write"]);
  const posts = [];
  page.on("request", request => {
    if (request.method() === "POST" && request.url().includes("/config/network")) posts.push(request.url());
  });
  await page.goto("/#configuration");
  const ssid = page.getByLabel("SSID", { exact: true });
  const pass = page.getByLabel("Passphrase", { exact: true });
  await ssid.fill("SSID draft");
  await pass.fill("secret draft");
  for (const field of [ssid, pass]) {
    await page.evaluate(() => navigator.clipboard.writeText("invalid\r\nplaintext"));
    await field.focus();
    await page.keyboard.press("Control+V");
    await expect(ssid).toHaveValue("SSID draft");
    await expect(pass).toHaveValue("secret draft");
    await expect(page.locator('#configuration [role="alert"]').filter({ hasText: /UTF-8 bytes/ })).toBeVisible();
  }
  expect(posts).toEqual([]);
});

/* Acceptance cases backing SC59/SC60 and SC79-SC84. These run against the WC
 * host API served by the ephemeral simulator launcher (sim_wc_server) over HTTP,
 * not file://. The launcher starts an uncommissioned ephemeral topology, so
 * assertions target the current safe, uncommissioned rendering rather than
 * legacy seeded scalar values or raw mode mutations. */

test.describe("SC59/SC60 - dashboard + live snapshot", () => {
  test("W00.skip focuses the current visible title without controller actions", async ({ page }) => {
    const writes = [];
    page.on("request", request => {
      if (!["GET", "HEAD", "OPTIONS"].includes(request.method())) writes.push(request.url());
    });
    await page.goto("/");
    const link = page.locator("#skip-link");
    await page.keyboard.press("Tab");
    await expect(link).toBeFocused();
    await expect(link).toBeInViewport();
    for (const [hash, route] of [["#dashboard", "dashboard"], ["#watering", "watering"], ["#history", "history"], ["#toString", "dashboard"]]) {
      await page.evaluate(value => { location.hash = value; }, hash);
      await expect(page.locator("#" + route)).toBeVisible();
      await expect(link).toHaveAttribute("href", "#" + route);
      await link.focus();
      await page.keyboard.press("Enter");
      await expect(page.locator("#h-" + route)).toBeFocused();
      await expect(page).toHaveURL(new RegExp(hash + "$"));
      await expect(page.locator('#safety-controls button', { hasText: "ABORT ALL" })).toBeVisible();
    }
    await page.evaluate(() => setLocale("ru"));
    await expect(link).toHaveText("Перейти к основному содержимому");
    await expect(link).toHaveAttribute("lang", "ru");
    await expect(page.locator("html")).toHaveAttribute("lang", "en");
    await page.evaluate(() => setLocale("en"));
    await expect(page.locator("html")).toHaveAttribute("lang", "en");
    await expect(link).toHaveAttribute("lang", "en");
    expect(writes).toEqual([]);
  });

  test("W00.skip href opens the current route as a native URL", async ({ page }) => {
    await page.goto("/#history");
    const href = await page.locator("#skip-link").getAttribute("href");
    expect(href).toBe("#history");
    await page.goto("/" + href);
    await expect(page.locator("#history")).toBeVisible();
    await expect(page.locator("#dashboard")).toBeHidden();
    await expect(page.locator('#safety-controls button', { hasText: "ABORT ALL" })).toBeVisible();
  });

  test("header shows connection and five sections render", async ({ page }) => {
    await page.goto("/");
    await expect(page.locator("#status-line")).not.toHaveText(/Unreachable/, { timeout: 8000 });
    for (const id of ["dashboard", "control", "diagnostics", "configuration", "history"]) {
      await expect(page.locator("#" + id)).toBeAttached();
    }
  });

  test("header icons reinforce localized status and retain narrow-screen STOP", async ({ page }) => {
    await page.setViewportSize({ width: 320, height: 640 });
    await page.addInitScript(() => {
      window.EventSource = class {
        constructor() { window.testStream = this; this.listeners = {}; }
        addEventListener(name, fn) { this.listeners[name] = fn; }
        close() {}
      };
    });
    const aborts = [];
    await page.route("**/api/v1/operations/abort", async route => {
      aborts.push({ method: route.request().method(), body: route.request().postData() });
      await route.fulfill({ status: 503, json: { error: "intercepted" } });
    });
    await page.goto("/#dashboard");
    await expect(page.locator("#status-line")).toHaveText("Connecting…");
    await expect(page.locator("#connection-announcement")).toHaveText("Connecting…");
    await page.evaluate(() => {
      window.statusMutations = [];
      const observer = new MutationObserver(records => window.statusMutations.push(...records.map(r => r.target.id)));
      for (const id of ["connection-announcement", "device-status"]) observer.observe(document.getElementById(id), { childList: true });
      window.emitStatus = degraded => window.testStream.listeners.snapshot({ data: JSON.stringify({
        source: "legacy", state: "ready", mode: "auto", degraded, watering_active: false, run_status: "idle"
      }) });
    });
    await page.evaluate(() => window.testStream.onerror());
    await expect(page.locator("#connection-announcement")).toHaveText("Unreachable");
    await page.evaluate(() => { window.statusMutations = []; });
    for (let i = 0; i < 3; i++) {
      await page.evaluate(() => connectSSE());
      await expect(page.locator("#status-line")).toHaveText("Connecting…");
      await expect(page.locator("#connection-announcement")).toHaveText("Unreachable");
      await page.evaluate(() => window.testStream.onerror());
    }
    expect(await page.evaluate(() => window.statusMutations)).toEqual([]);
    await page.evaluate(() => { setLocale("ru"); connectSSE(); });
    await expect(page.locator("#status-line")).toHaveText("Подключение…");
    await expect(page.locator("#connection-announcement")).toHaveText("Нет связи");
    await page.evaluate(() => { window.emitStatus(false); setLocale("en"); });
    await expect(page.locator("#status-line")).toHaveText("Connected");
    await expect(page.locator("#device-status")).toHaveText("OK");
    const clusters = page.locator(".header-cluster");
    await expect(clusters).toHaveCount(2);
    await expect(clusters.locator('[aria-hidden="true"]')).toHaveCount(5);
    await expect(page.locator("#status-line")).toHaveAttribute("aria-hidden", "true");
    for (const selector of ["#connection-announcement", "#device-status", ".brand", "#header-date", "#header-time"]) {
      expect(await page.locator(selector).evaluate(node => !!node.closest('[aria-hidden="true"]'))).toBe(false);
    }
    await expect(page.locator('#connection-announcement[role="status"]')).toHaveText("Connected");
    await expect(page.locator('#device-status[role="status"]')).toBeVisible();
    await expect(page.locator('#safety-controls button', { hasText: "ABORT ALL" })).toBeInViewport();
    expect(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth)).toBe(true);
    await page.evaluate(() => { window.statusMutations = []; window.testStream.onerror(); });
    await expect(page.locator("#status-line")).toHaveText("Snapshot received; refreshing");
    const positions = await clusters.evaluateAll(nodes => nodes.map(node => node.getBoundingClientRect().top));
    expect(positions[1]).toBeGreaterThan(positions[0]);
    await expect(page.locator("#connection-icon")).toHaveText("⚠");
    await expect(page.locator("#connection-announcement")).toHaveText("Connected");
    await page.evaluate(() => setState({ connection: "live" }));
    await expect(page.locator("#status-line")).toHaveText("Connected");
    expect(await page.evaluate(() => window.statusMutations)).toEqual([]);
    await page.evaluate(() => { connectSSE(); window.emitStatus(true); setLocale("ru"); });
    await expect(page.locator("#device-icon")).toHaveText("⚠");
    await expect(page.locator("#status-line")).toHaveText("Подключено");
    await expect(page.locator("#connection-announcement")).toHaveText("Подключено");
    await expect(page.locator("#device-status")).toHaveText("Предупр.");
    await expect(page.locator("#device-status")).toHaveAttribute("lang", "ru");
    await expect(page.locator("#connection-announcement")).toHaveAttribute("lang", "ru");
    await expect(page.locator("html")).toHaveAttribute("lang", "en");
    await page.evaluate(() => setState({ connected: false, connection: "reconnecting" }));
    await expect(page.locator("#connection-icon")).toHaveText("✖");
    await expect(page.locator("#device-icon")).toHaveText("?");
    await expect(page.locator("#status-line")).toHaveText("Нет связи");
    await expect(page.locator("#device-status")).toHaveText("неизвестно");
    await page.evaluate(() => { window.statusMutations = []; });
    for (let i = 0; i < 3; i++) {
      await page.evaluate(() => connectSSE());
      await expect(page.locator("#status-line")).toHaveText("Подключение…");
      await expect(page.locator("#connection-announcement")).toHaveText("Нет связи");
      await page.evaluate(() => window.testStream.onerror());
    }
    expect(await page.evaluate(() => window.statusMutations)).toEqual([]);
    await page.evaluate(() => { connectSSE(); window.emitStatus(false); });
    await expect(page.locator("#connection-announcement")).toHaveText("Подключено");
    const abort = page.locator('#safety-controls button');
    await expect(abort).toBeInViewport();
    await abort.click();
    expect(aborts).toEqual([{ method: "POST", body: "{}" }]);
  });

  test("brand links to Home and Home marks no destination active", async ({ page }) => {
    await page.goto("/#control");
    const brand = page.getByRole("link", { name: "TIS Web FrontEnd" });
    await expect(brand).toHaveAttribute("href", "#dashboard");
    await brand.focus();
    await expect(brand).toBeFocused();
    await page.keyboard.press("Enter");
    await expect(page).toHaveURL(/#dashboard$/);
    await expect(page.locator("#dashboard")).toBeVisible();
    await expect(page.locator(".app-nav a.active")).toHaveCount(0);
    await expect(page.locator('.app-nav a[aria-current="page"]')).toHaveCount(0);
  });

  test("pinned global STOP is reachable outside route forms", async ({ page }) => {
    await page.goto("/#dashboard");
    const abort = page.locator('#safety-controls button', { hasText: "ABORT ALL" });
    await expect(abort).toBeAttached();
    await expect(abort).toBeEnabled();
  });

  test("bottom navigation exposes six destinations and preserves route markers", async ({ page }) => {
    await page.goto("/#dashboard");
    await expect(page.locator(".app-nav a")).toHaveText([
      "Control", "Status", "Configuration", "Logs", "History", "Debug"
    ]);
    for (const [route, destination] of [
      ["control", "control"], ["system-checks", "system-checks"],
      ["configuration", "configuration"], ["logs", "logs"],
      ["history", "history"], ["diagnostics", "diagnostics"],
      ["watering", "control"], ["maintenance", "configuration"],
      ["updates", "diagnostics"]
    ]) {
      await page.goto("/#" + route);
      await expect(page.locator("#" + route)).toBeVisible();
      await expect(page.locator(".app-nav a.active")).toHaveCount(1);
      await expect(page.locator('.app-nav a[data-route="' + destination + '"]')).toHaveAttribute("aria-current", "page");
      await expect(page.locator('#safety-controls button', { hasText: "ABORT ALL" })).toBeVisible();
    }
  });

  test("leaving Logs disposes its active view before navigating away", async ({ page }) => {
    await page.goto("/#logs");
    await expect(page.locator("#logs")).toBeVisible();
    await page.evaluate(() => {
      window.__logsLeaves = 0;
      const original = logsDispose;
      logsDispose = function () {
        window.__logsLeaves++;
        return original();
      };
    });
    await page.locator('.app-nav a[data-route="control"]').click();
    await expect(page.locator("#logs")).toBeHidden();
    await expect(page.locator("#control")).toBeVisible();
    expect(await page.evaluate(() => window.__logsLeaves)).toBe(1);
  });

  test("logs destination renders the scalar evidence list", async ({ page }) => {
    await page.goto("/#logs");
    await expect(page.locator("#logs-list")).toBeAttached();
    const refresh = page.locator("#logs-list > button").first();
    await expect(refresh).toBeEnabled();
    if (await page.locator("#logs-list h3").count() === 0) await refresh.click();
    await expect(page.locator("#logs-list h3")).toHaveText("Log");
  });

  test("Logs handoff preserves scope and reports unavailable owner operations", async ({ page }) => {
    const writes = [];
    page.on("request", request => { if (!["GET", "HEAD", "OPTIONS"].includes(request.method())) writes.push(request.url()); });
    await page.goto("/?other=keep&history_op_zone_id=3#logs");
    await page.getByRole("link", { name: "History Operations: filters and export" }).click();
    await expect(page).toHaveURL(/\?other=keep&history_op_zone_id=3#history$/);
    await expect(page.getByText("Owner-backed History Operations unavailable; scalar telemetry is not operation history.")).toBeVisible();
    await expect(page.locator('#safety-controls button', { hasText: "ABORT ALL" })).toBeVisible();
    await page.goBack();
    await expect(page).toHaveURL(/#logs$/);
    expect(writes).toEqual([]);
  });

  test("dashboard status card renders its metric rows", async ({ page }) => {
    await page.goto("/#dashboard");
    await expect(page.locator("#status-card .status-overall")).toBeAttached();
    for (const label of ["Uptime", "Battery", "Capacity", "Fullness", "Light", "Temp"]) {
      await expect(page.locator("#status-card")).toContainText(label);
    }
  });

  test("header clock shows unavailable without a controller clock", async ({ page }) => {
    await page.goto("/#dashboard");
    await expect(page.locator("#header-time")).toHaveText("--:--");
    await expect(page.locator("#header-date")).toHaveText("--/--/--");
  });
});

test.describe("SC79-SC84 - control, diagnostics, history", () => {
  test("setup checklist warns before discarding drafts and returns without mutations", async ({ page }) => {
    const writes = [];
    page.on("request", request => { if (!["GET", "HEAD", "OPTIONS"].includes(request.method())) writes.push(request.url()); });
    await page.goto("/?keep=setup#configuration");
    const link = page.locator("#config-setup-controller-time a");
    await expect(link).toBeVisible();
    const draft = page.locator("#configuration-content textarea").first();
    const secret = page.locator('#configuration-content input[type="password"]');
    await draft.fill("unsaved setup draft");
    await secret.fill("private-secret");
    page.once("dialog", dialog => dialog.dismiss());
    await link.click();
    await expect(draft).toHaveValue("unsaved setup draft");
    await expect(secret).toHaveValue("private-secret");
    await expect(page).toHaveURL(/#configuration$/);
    page.once("dialog", dialog => dialog.accept());
    await link.click();
    await expect(page).toHaveURL(/\?keep=setup#system-checks$/);
    await expect(page.locator("#h-system-checks")).toBeFocused();
    await expect(page.locator("#configuration-content")).toBeEmpty();
    await expect(page.getByRole("link", { name: "Return to setup checklist" })).toBeVisible();
    await page.goBack();
    await expect(link).toBeFocused();
    await expect(draft).not.toHaveValue("unsaved setup draft");
    await expect(secret).toHaveValue("");
    await draft.fill("updated draft");
    page.once("dialog", dialog => dialog.dismiss());
    await page.goForward();
    await expect(draft).toHaveValue("updated draft");
    await expect(page).toHaveURL(/#configuration$/);
    page.once("dialog", dialog => dialog.dismiss());
    await page.goForward();
    await expect(page).toHaveURL(/#configuration$/);
    await expect(draft).toHaveValue("updated draft");
    page.once("dialog", dialog => dialog.accept());
    await page.goForward();
    await expect(page.locator("#h-system-checks")).toBeFocused();
    await page.getByRole("link", { name: "Return to setup checklist" }).click();
    await expect(link).toBeFocused();
    await expect(draft).not.toHaveValue("updated draft");
    await draft.fill("back draft");
    for (let i = 0; i < 2; i++) {
      page.once("dialog", dialog => dialog.dismiss());
      await page.goBack();
      await expect(page).toHaveURL(/#configuration$/);
      await expect(draft).toHaveValue("back draft");
    }
    page.once("dialog", dialog => dialog.accept());
    await page.goBack();
    await expect(page).toHaveURL(/#system-checks$/);
    await page.goForward();
    await expect(link).toBeVisible();
    await expect(draft).not.toHaveValue("back draft");
    page.once("dialog", dialog => dialog.accept());
    await page.goto("/?keep=setup#dashboard");
    await expect(page.locator("#dashboard")).toBeVisible();
    await page.goto("/?keep=setup#system-checks");
    await expect(page.getByRole("link", { name: "Return to Diagnostics" })).toBeVisible();
    await page.reload();
    await expect(page.getByRole("link", { name: "Return to Diagnostics" })).toBeVisible();
    expect(writes).toEqual([]);
  });
  test("slow checklist return guards Forward and does not steal focus after interaction", async ({ page }) => {
    let hold = false, release, arrived;
    const pending = new Promise(resolve => { release = resolve; });
    const received = new Promise(resolve => { arrived = resolve; });
    const writes = [];
    page.on("request", request => { if (!["GET", "HEAD", "OPTIONS"].includes(request.method())) writes.push(request.url()); });
    await page.route("**/api/v1/network", async route => {
      if (hold) { arrived(); await pending; }
      await route.continue().catch(() => {});
    });
    await page.goto("/#configuration");
    const link = page.locator("#config-setup-controller-time a");
    await expect(link).toBeVisible();
    page.once("dialog", dialog => dialog.accept());
    await link.click();
    await expect(page.locator("#system-checks")).toBeVisible();
    hold = true;
    await page.goBack();
    await received;
    const ssid = page.getByLabel("SSID", { exact: true });
    await ssid.fill("slow return draft");
    page.once("dialog", dialog => dialog.dismiss());
    await page.locator('.app-nav a[data-route="control"]').click();
    await expect(page).toHaveURL(/#configuration$/);
    await expect(ssid).toHaveValue("slow return draft");
    page.once("dialog", dialog => dialog.dismiss());
    await page.goForward();
    await expect(page).toHaveURL(/#configuration$/);
    await expect(ssid).toHaveValue("slow return draft");
    await ssid.focus();
    release();
    await expect(link).toBeVisible();
    await expect(ssid).toBeFocused();
    page.once("dialog", dialog => dialog.accept());
    await page.goForward();
    await expect(page).toHaveURL(/#system-checks$/);
    await expect(page.locator("#configuration-content")).toBeEmpty();
    expect(writes).toEqual([]);
  });
  for (const interaction of ["scroll-event", "wheel"]) {
    test(`checklist return distinguishes ${interaction} during async rendering`, async ({ page }) => {
      let hold = false, release, arrived;
      const pending = new Promise(resolve => { release = resolve; });
      const received = new Promise(resolve => { arrived = resolve; });
      const writes = [];
      page.on("request", request => { if (!["GET", "HEAD", "OPTIONS"].includes(request.method())) writes.push(request.url()); });
      await page.route("**/api/v1/network", async route => {
        if (hold) { arrived(); await pending; }
        await route.continue().catch(() => {});
      });
      await page.goto("/?keep=focus#configuration");
      const link = page.locator("#config-setup-controller-time a");
      await expect(link).toBeVisible();
      page.once("dialog", dialog => dialog.accept());
      await link.click();
      await expect(page.locator("#h-system-checks")).toBeFocused();
      hold = true;
      await page.goBack(); await received;
      if (interaction === "scroll-event") {
        await page.evaluate(() => document.dispatchEvent(new Event("scroll")));
      } else {
        await page.evaluate(() => { window.__wheelObserved = new Promise(resolve => document.addEventListener("wheel", resolve, { once: true })); });
        await page.mouse.wheel(0, 100);
        await page.evaluate(() => window.__wheelObserved);
      }
      release();
      await expect(link).toBeVisible();
      if (interaction === "scroll-event") await expect(link).toBeFocused();
      else await expect(link).not.toBeFocused();
      await expect(page).toHaveURL(/\?keep=focus#configuration$/);
      expect(writes).toEqual([]);
    });
  }
  test("modified checklist click opens direct checks without discarding the original draft", async ({ page, context }) => {
    await page.goto("/?keep=modified#configuration");
    const link = page.locator("#config-setup-controller-time a");
    await expect(link).toBeVisible();
    const draft = page.locator("#configuration-content textarea").first();
    await draft.fill("original draft");
    const popupPromise = context.waitForEvent("page");
    await link.click({ modifiers: ["Control"] });
    const popup = await popupPromise;
    await expect(popup).toHaveURL(/\?keep=modified#system-checks$/);
    await expect(popup.getByRole("link", { name: "Return to Diagnostics" })).toBeVisible();
    await expect(page).toHaveURL(/#configuration$/);
    await expect(draft).toHaveValue("original draft");
    await popup.close();
  });
  test("missing history metadata fails closed without discarding the draft", async ({ page }) => {
    await page.goto("/#configuration");
    const link = page.locator("#config-setup-controller-time a");
    await expect(link).toBeVisible();
    page.once("dialog", dialog => dialog.accept());
    await link.click();
    await expect(page.locator("#system-checks")).toBeVisible();
    await page.evaluate(() => history.replaceState(null, ""));
    await page.goBack();
    const draft = page.locator("#configuration-content textarea").first();
    await draft.fill("keep this draft");
    let dialogs = 0;
    page.on("dialog", async dialog => { dialogs++; if (dialog.type() === "confirm") await dialog.dismiss(); else await dialog.accept(); });
    await page.goForward();
    await expect.poll(() => dialogs).toBe(2);
    await expect(page.locator("#configuration")).toBeVisible();
    await expect(page).toHaveURL(/#configuration$/);
    await expect(draft).toHaveValue("keep this draft");
    await draft.fill("still editable");
    await page.locator('.app-nav a[data-route="control"]').click();
    await expect(draft).toHaveValue("still editable");
    await expect(page).toHaveURL(/#configuration$/);
    page.removeAllListeners("dialog");
    page.once("dialog", dialog => dialog.accept());
    await page.locator('.app-nav a[data-route="control"]').click();
    await expect(page.locator("#control")).toBeVisible();
  });
  test("a held Configuration read completes during cancelled history compensation", async ({ page }) => {
    let hold = false, release, arrived;
    const pending = new Promise(resolve => { release = resolve; });
    const received = new Promise(resolve => { arrived = resolve; });
    await page.route("**/api/v1/network", async route => {
      if (hold) { arrived(); await pending; }
      await route.continue().catch(() => {});
    });
    await page.route("**/api/v1/config/settings", route => route.request().method() === "POST"
      ? route.fulfill({ json: {} }) : route.continue());
    await page.goto("/#configuration");
    const link = page.locator("#config-setup-controller-time a");
    await expect(link).toBeVisible();
    page.once("dialog", dialog => dialog.accept()); await link.click();
    await expect(page.locator("#system-checks")).toBeVisible();
    hold = true; await page.goBack(); await received;
    const ssid = page.getByLabel("SSID", { exact: true });
    await ssid.fill("compensation draft");
    await page.evaluate(() => {
      const go = history.go.bind(history);
      history.go = delta => { window.finishCompensation = () => go(delta); };
    });
    page.once("dialog", dialog => dialog.dismiss()); await page.goForward();
    await expect(page).toHaveURL(/#system-checks$/);
    await page.evaluate(() => saveSettings({ poll_period_ms: 1 }));
    release();
    await expect(link).toBeVisible();
    await expect(ssid).toHaveValue("compensation draft");
    await page.evaluate(() => window.finishCompensation());
    await expect(page).toHaveURL(/#configuration$/);
    await expect(ssid).toHaveValue("compensation draft");
    await expect(page.locator("#configuration-content")).toContainText("Controller settings save");
    await expect(page.locator("#configuration-content")).toContainText("outcome is not qualified");
    await expect(ssid).toBeFocused();
  });
  test("concurrent legacy save uncertainty stays scoped and survives reload", async ({ page }) => {
    for (const failed of ["vc", "settings"]) {
      for (const failFirst of [true, false]) {
        const gates = {}, seen = {};
        for (const key of ["vc", "settings"]) {
          gates[key] = {};
          gates[key].wait = new Promise(resolve => { gates[key].release = resolve; });
          seen[key] = new Promise(resolve => { gates[key].arrived = resolve; });
        }
        await page.route(/\/api\/v1\/config\/(vc|settings)$/, async route => {
          if (route.request().method() !== "POST") return route.continue();
          const key = new URL(route.request().url()).pathname.split("/").pop();
          gates[key].arrived(); await gates[key].wait;
          await route.fulfill(key === failed ? { status: 503, json: { error: "intercepted" } } : { json: {} });
        });
        await page.goto("/#configuration");
        await page.evaluate(() => sessionStorage.clear());
        await page.reload();
        await expect(page.locator("#config-setup")).toBeVisible();
        await page.evaluate(() => { window.saveTests = Promise.all([saveVcConfig({ serial: "VC-1" }), saveSettings({ poll_period_ms: 1 })]); });
        await Promise.all(Object.values(seen));
        const success = failed === "vc" ? "settings" : "vc";
        gates[failFirst ? failed : success].release();
        await expect(page.locator("#configuration-content")).toContainText("outcome is not qualified");
        gates[failFirst ? success : failed].release();
        await page.evaluate(() => window.saveTests);
        const card = page.locator("#configuration-content");
        await expect(card.getByRole("status").filter({ hasText: "outcome is not qualified" })).toHaveCount(2);
        await page.reload();
        await expect(card).toContainText(failed === "vc" ? "VC configuration save" : "Controller settings save");
        await expect(card.getByRole("status").filter({ hasText: "outcome is not qualified" })).toHaveCount(2);
        await page.unrouteAll({ behavior: "wait" });
      }
    }
  });
  test("legacy pending marker survives reload and storage denial prevents dispatch", async ({ page }) => {
    let release, arrived, posts = 0;
    const pending = new Promise(resolve => { release = resolve; });
    const received = new Promise(resolve => { arrived = resolve; });
    await page.route("**/api/v1/config/vc", async route => {
      if (route.request().method() !== "POST") return route.continue();
      posts++; arrived(); await pending; await route.fulfill({ json: {} }).catch(() => {});
    });
    await page.goto("/#configuration");
    await page.evaluate(() => sessionStorage.clear()); await page.reload();
    await expect(page.locator("#config-setup")).toBeVisible();
    await page.evaluate(() => { saveVcConfig({ serial: "VC-1" }); });
    await received;
    expect(await page.evaluate(() => sessionStorage.getItem("config-save-uncertain-vc"))).toBe("1");
    await page.reload();
    await expect(page.locator("#configuration-content")).toContainText("outcome is not qualified");
    await page.evaluate(() => saveVcConfig({ serial: "VC-1" }));
    expect(posts).toBe(1);
    release();
    await page.evaluate(() => {
      Storage.prototype.setItem = function () { throw new Error("denied"); };
    });
    await page.evaluate(() => saveSettings({ poll_period_ms: 1 }));
    await expect(page.locator("#configuration-content")).toContainText("Save blocked: the pending warning could not be stored");
    expect(posts).toBe(1);
  });
  test("legacy settings button fences pending saves and re-enables after a qualified response", async ({ page }) => {
    let release, arrived, posts = 0;
    const pending = new Promise(resolve => { release = resolve; });
    const received = new Promise(resolve => { arrived = resolve; });
    const settings = { write_fenced: false, diagnostic_mode: false, battery_alarm_pct: 1, battery_warn_pct: 2,
      pressure_tolerance_pct: 3, pressure_alarm_pct: 4, flow_tolerance_pct: 5, temp_tolerance_mc: 6,
      poll_period_ms: 7, timeout_ms: 8, retry_delay_ms: 9 };
    await page.route("**/api/v1/config/owner", route => route.fulfill({ json: { attached: false } }));
    await page.route("**/api/v1/config/zones", route => route.fulfill({ json: { zones: [] } }));
    await page.route("**/api/v1/config/vc", route => route.fulfill({ json: { vcs: [] } }));
    await page.route("**/api/v1/config/settings", async route => {
      if (route.request().method() !== "POST") return route.fulfill({ json: settings });
      posts++; arrived(); await pending;
      return route.fulfill({ json: { ...settings, ...route.request().postDataJSON(), write_fenced: posts === 2 } });
    });
    await page.goto("/#configuration");
    const button = page.locator('[data-config-save="settings"]');
    await expect(button).toBeEnabled();
    await button.click(); await received;
    await expect(button).toBeDisabled();
    await expect(page.locator("#configuration-content")).toContainText("Save pending");
    release();
    await expect(button).toBeEnabled();
    await expect(page.locator("#configuration-content")).toContainText("Save completed");
    expect(await page.evaluate(() => sessionStorage.getItem("config-save-uncertain-settings"))).toBe("done");
    await button.click();
    await expect.poll(() => posts).toBe(2);
    await expect(button).toBeDisabled();
    await expect(page.locator("#configuration-content")).toContainText("controller reports settings writes are fenced");
    await page.evaluate(() => loadConfiguration());
    await expect(button).toBeEnabled();
  });
  test("VC not-found remains fenced across reload and topology changes", async ({ page }) => {
    let updated = false, posts = 0;
    await page.route("**/api/v1/config/owner", route => route.fulfill({ json: { attached: false } }));
    await page.route("**/api/v1/config/settings", route => route.fulfill({ json: { diagnostic_mode: false } }));
    await page.route("**/api/v1/network", route => route.fulfill({ json: { bus: "ok", pc_count: 0,
      vc_count: 1, pcs: [], vcs: [{ serial: updated ? "VC-2" : "VC-1" }] } }));
    await page.route("**/api/v1/config/zones", route => route.fulfill({ json: { zones: [{ vcs: [{ serial: updated ? "VC-2" : "VC-1" }] }] } }));
    await page.route("**/api/v1/config/vc", route => {
      if (route.request().method() !== "POST") return route.fulfill({ json: { vcs: [] } });
      posts++; updated = true;
      return route.fulfill({ status: 404, json: { error: "not_found" } });
    });
    await page.goto("/#configuration");
    let button = page.locator('[data-config-save="vc"]');
    await expect(button).toBeEnabled(); await button.click();
    await expect(button).toBeDisabled();
    await expect(page.locator("#configuration-content")).toContainText("VC was not found");
    await expect(page.locator("#configuration-content")).toContainText("THIS TAB only");
    expect(posts).toBe(1);
    await page.reload();
    button = page.locator('[data-config-save="vc"]');
    await expect(button).toBeDisabled();
    await expect(page.locator("#configuration-content")).toContainText("VC VC-2");
    await expect(page.locator("#configuration-content")).toContainText("topology API cannot establish whether its source is available");
    expect(await page.evaluate(() => sessionStorage.getItem("config-save-uncertain-vc"))).toBe("topology");
  });
  test("reset after ownership changes keeps legacy policy drafts and disables writes", async ({ page }) => {
    let attached = false, reset = false, ownerAfterReset = 0;
    await page.route("**/api/v1/config/owner", route => {
      if (reset) ownerAfterReset++;
      return route.fulfill({ json: attached ? { attached: true, available: true, ready: true,
        revision: "41", effective_revision: "41" } : { attached: false } });
    });
    await page.route("**/api/v1/config/zones", route => route.fulfill({ json: { configured: true, zones: [{ id: "1", vcs: [{ serial: "VC-1" }] }] } }));
    await page.route("**/api/v1/config/vc", route => route.fulfill({ json: { vcs: [{ serial: "VC-1", calib_gain: 1000, calib_offset: 0 }] } }));
    await page.route("**/api/v1/config/settings", route => route.fulfill({ json: { write_fenced: false,
      diagnostic_mode: false, battery_alarm_pct: 1, battery_warn_pct: 2, pressure_tolerance_pct: 3,
      pressure_alarm_pct: 4, flow_tolerance_pct: 5, temp_tolerance_mc: 6, poll_period_ms: 7,
      timeout_ms: 8, retry_delay_ms: 9 } }));
    await page.route("**/api/v1/config/owner/import/reset", route => {
      reset = true; return route.fulfill({ json: { revision: "42", count: 0, committed: true, durable: true } });
    });
    await page.goto("/#configuration");
    const draft = page.getByLabel("Battery alarm %");
    await draft.fill("17");
    await expect(page.locator("#config-setup-mapping")).toHaveAttribute("data-setup-state", "complete");
    await expect(page.locator("#config-setup-calibration")).toHaveAttribute("data-setup-state", "complete");
    attached = true;
    await page.getByRole("button", { name: "Reset irrigation configuration" }).click();
    const dialog = page.getByRole("dialog");
    await dialog.locator('input[type="text"]').fill("RESET");
    await dialog.getByRole("button", { name: "Confirm reset" }).click();
    await expect(page.locator("#configuration-content")).toContainText("Policy refresh was not applied");
    await expect(draft).toHaveValue("17");
    await expect(page.locator("#config-setup-mapping")).toHaveAttribute("data-setup-state", "unavailable");
    await expect(page.locator("#config-setup-calibration")).toHaveAttribute("data-setup-state", "unavailable");
    expect(await page.evaluate(() => [state.config.zones, state.config.vcConfig, state.config.settings,
      state.config.owner, state.config.ownerZones])).toEqual([null, null, null, null, null]);
    await expect(page.locator('[data-config-save="settings"]')).toBeDisabled();
    expect(ownerAfterReset).toBe(0);
  });
  test("Diagnostics checks handoff is keyboard navigable and read-only with pending departure", async ({ page }) => {
    const writes = [];
    page.on("request", request => { if (!['GET', 'HEAD', 'OPTIONS'].includes(request.method())) writes.push(request.url()); });
    let release, arrived;
    const waiting = new Promise(resolve => { release = resolve; });
    const received = new Promise(resolve => { arrived = resolve; });
    await page.route("**/api/v1/network", async route => { arrived(); await waiting; await route.continue().catch(() => {}); });
    await page.goto("/?other=keep&history_op_zone_id=3#diagnostics", { waitUntil: "domcontentloaded" });
    await received;
    const link = page.getByRole("link", { name: "Open system checks (navigation only)" });
    await link.focus(); await expect(link).toBeFocused(); await page.keyboard.press("Enter");
    await expect(page).toHaveURL(/\?other=keep&history_op_zone_id=3#system-checks$/);
    await expect(page.locator("#system-checks")).toBeVisible();
    await expect(page.locator("#h-system-checks")).toBeFocused();
    await expect(page.locator('#safety-controls button', { hasText: "ABORT ALL" })).toBeVisible();
    release();
    const back = page.getByRole("link", { name: "Return to Diagnostics" });
    await page.evaluate(() => setLocale("ru"));
    await back.focus(); await page.keyboard.press("Enter");
    await expect(page).toHaveURL(/\?other=keep&history_op_zone_id=3#diagnostics$/);
    await expect(page.locator("#h-diagnostics")).toBeFocused();
    await expect(page.getByRole("link", { name: "Открыть проверки системы (только переход)" })).toBeVisible();
    await page.getByRole("link", { name: "Открыть проверки системы (только переход)" }).click();
    await expect(page.getByRole("link", { name: "Вернуться к диагностике" })).toBeVisible();
    expect(writes).toEqual([]);
  });

  test("checks return restores Diagnostics inputs only and refreshes an active report without mutations", async ({ page }) => {
    const writes = [], reads = [];
    page.on("request", request => { if (!["GET", "HEAD", "OPTIONS"].includes(request.method())) writes.push(request.url()); });
    await page.route("**/api/v1/config/owner", route => route.fulfill({ json: {
      available: true, durable: true, ready: true, revision: "1", effective_revision: "1" } }));
    await page.route("**/api/v1/config/zones", route => route.fulfill({ json: {
      revision: "1", total: 1, offset: 0, next_offset: null, zones: [{ id: "42" }] } }));
    await page.route("**/api/v1/check-runs", route => {
      reads.push(route.request().method());
      return route.fulfill({ json: { run_id: 7, status: reads.length === 1 ? "running" : "completed", planned: [], results: [] } });
    });
    await page.goto("/?unrelated=draft#diagnostics");
    const zone = page.getByLabel("Commissioned zone", { exact: true });
    await expect(zone.locator('option[value="42"]')).toBeAttached();
    await zone.selectOption("42");
    await page.locator("#diagnostics-lookup-id").fill("12345678901234567890");
    await page.getByRole("link", { name: "Open system checks (navigation only)" }).click();
    await expect(page.locator("#h-system-checks")).toBeFocused();
    await expect(page.locator(".check-report")).toContainText("running");
    await page.getByRole("button", { name: "Medium" }).click();
    await page.getByRole("button", { name: "Refresh check report" }).click();
    await expect(page.locator(".check-report")).toContainText("complete");
    await expect(page.getByRole("button", { name: "Medium" })).toHaveAttribute("aria-pressed", "true");
    await page.getByRole("link", { name: "Return to Diagnostics" }).click();
    await expect(page.locator("#h-diagnostics")).toBeFocused();
    await expect(zone).toHaveValue("42");
    await expect(page.locator("#diagnostics-lookup-id")).toHaveValue("12345678901234567890");
    await expect(page.locator("#diagnostics-lookup-result")).toBeEmpty();
    await expect(page).toHaveURL(/\?unrelated=draft#diagnostics$/);
    expect(reads).toEqual(["GET", "GET"]); expect(writes).toEqual([]);
  });

  test("changing hash during the start owner recheck never dispatches a check", async ({ page }) => {
    let ownerReads = 0, release, arrived;
    const pending = new Promise(resolve => { release = resolve; });
    const waiting = new Promise(resolve => { arrived = resolve; });
    const writes = [];
    page.on("request", request => { if (!["GET", "HEAD", "OPTIONS"].includes(request.method())) writes.push(request.url()); });
    await page.route("**/api/v1/config/owner", async route => {
      if (++ownerReads === 2) { arrived(); await pending; }
      await route.fulfill({ json: { attached: false, available: false, durable: false } }).catch(() => {});
    });
    await page.goto("/#system-checks");
    await page.getByRole("button", { name: "Minimal" }).click();
    await page.getByRole("button", { name: "Review selected checks" }).click();
    await page.getByRole("button", { name: "Confirm and run reviewed checks" }).click();
    await waiting;
    await page.evaluate(() => { location.hash = "#diagnostics"; });
    release();
    await expect(page.locator("#diagnostics")).toBeVisible();
    await expect(page.locator('#safety-controls button', { hasText: "ABORT ALL" })).toBeVisible();
    expect(writes).toEqual([]);
  });

  test("check uncertainty remains visible and failed refresh cannot enable stale cancellation", async ({ page, baseURL }) => {
    let release, arrived, reads = 0;
    const pending = new Promise(resolve => { release = resolve; });
    const dispatched = new Promise(resolve => { arrived = resolve; });
    const writes = [];
    await page.route("**/api/v1/config/owner", route => route.fulfill({ json: {
      attached: false, available: false, durable: false } }));
    await page.route("**/api/v1/check-runs**", async route => {
      if (++reads === 2) return route.fulfill({ json: { run_id: 9, status: "idle", planned: [], results: [] } });
      if (reads === 3) return route.fulfill({ status: 503, json: { error: "offline" } });
      return route.fulfill({ json: { run_id: 9, status: "running", planned: [], results: [] } });
    });
    const expectedWrite = { origin: new URL(baseURL).origin, path: "/api/v1/check-runs",
      method: "POST", body: '{"checks":[1,2]}' };
    await page.route("**/*", async route => {
      const request = route.request();
      if (["GET", "HEAD", "OPTIONS"].includes(request.method())) return route.fallback();
      const url = new URL(request.url());
      const write = { origin: url.origin, path: url.pathname + url.search, method: request.method(), body: request.postData() };
      writes.push(write);
      if (write.origin !== expectedWrite.origin || write.path !== expectedWrite.path ||
          write.method !== expectedWrite.method || write.body !== expectedWrite.body || writes.length !== 1)
        return route.abort("blockedbyclient");
      arrived(); await pending;
      return route.fulfill({ status: 503, json: { error: "intercepted" } });
    });
    await page.goto("/#system-checks");
    const cancel = page.getByRole("button", { name: "Cancel run" });
    const run = page.getByRole("button", { name: "Confirm and run reviewed checks" });
    const review = page.getByRole("button", { name: "Review selected checks" });
    const refresh = page.getByRole("button", { name: "Refresh check report" });
    await expect(cancel).toBeEnabled();
    await page.getByRole("button", { name: "Minimal" }).click();
    await review.click();
    await expect(run).toBeDisabled();
    await refresh.click();
    await expect(cancel).toBeDisabled();
    await expect(review).toBeEnabled();
    await expect(run).toBeDisabled();
    await review.click();
    await expect(run).toBeEnabled();
    await run.click();
    await dispatched;
    const uncertainty = page.getByText(/A previous check request may have reached the service/);
    await expect(uncertainty).toBeVisible();
    release();
    await expect(page.getByText(/intercepted/)).toBeVisible();
    await page.getByRole("button", { name: "Medium" }).click();
    await expect(uncertainty).toBeVisible();
    await refresh.click();
    await expect(cancel).toBeDisabled();
    await expect(review).toBeDisabled();
    await expect(run).toBeDisabled();
    await expect(uncertainty).toBeVisible();
    const stale = page.getByText(/Check report is stale or unavailable/);
    await expect(stale).toBeVisible();
    await page.getByRole("button", { name: "Maximum" }).click();
    await expect(stale).toBeVisible();
    await refresh.click();
    await expect(cancel).toBeEnabled();
    await expect(uncertainty).toBeVisible();
    await expect(stale).toBeHidden();
    expect(writes).toEqual([expectedWrite]);
    await expect(page.getByText(/uncertainty is kept only in this page/)).toBeVisible();
  });

  test("timed-out check start stays ambiguous without replay", async ({ page }) => {
    let release, arrived;
    const pending = new Promise(resolve => { release = resolve; });
    const dispatched = new Promise(resolve => { arrived = resolve; });
    const writes = [];
    await page.route("**/api/v1/config/owner", route => route.fulfill({ json: {
      attached: false, available: false, durable: false } }));
    await page.route("**/api/v1/check-runs", async route => {
      if (route.request().method() === "POST") {
        writes.push(route.request().url()); arrived(); await pending;
        return route.fulfill({ json: { run_id: 8, status: "running" } }).catch(() => {});
      }
      return route.fulfill({ json: { run_id: 0, status: "idle", planned: [], results: [] } });
    });
    await page.goto("/#system-checks");
    await page.getByRole("button", { name: "Minimal" }).click();
    await page.getByRole("button", { name: "Review selected checks" }).click();
    await page.getByRole("button", { name: "Confirm and run reviewed checks" }).click();
    await dispatched;
    await expect(page.getByText(/Check request timed out or was cancelled/)).toBeVisible({ timeout: 6000 });
    await expect(page.getByText(/A previous check request may have reached the service/)).toBeVisible();
    release();
    await page.getByRole("button", { name: "Medium" }).click();
    await expect(page.getByText(/Check report is stale or unavailable/)).toBeVisible();
    await expect(page.getByText(/A previous check request may have reached the service/)).toBeVisible();
    expect(writes).toHaveLength(1);
  });

  test("raw control mode radios are absent in the owner lifecycle view", async ({ page }) => {
    await page.goto("/#control");
    await expect(page.locator('input[value="test"]')).not.toBeAttached();
    await expect(page.getByText("Owner clean-run lifecycle")).toBeAttached();
  });

  test("system checks render presets and a report", async ({ page }) => {
    await page.goto("/#system-checks");
    await expect(page.getByRole("button", { name: "Minimal" })).toBeAttached();
    await expect(page.getByRole("button", { name: "Maximum" })).toBeAttached();
    await expect(page.locator(".check-report")).toBeAttached();
  });

  test("owner gate retries with GET and preserves the reviewed check draft", async ({ page }) => {
    let ownerReads = 0; const writes = [];
    page.on("request", request => { if (!["GET", "HEAD", "OPTIONS"].includes(request.method())) writes.push(request.url()); });
    await page.route("**/api/v1/config/owner", route => {
      if (++ownerReads === 1) return route.fulfill({ status: 503, json: { error: "offline" } });
      return route.fulfill({ json: { attached: false, available: false, durable: false } });
    });
    await page.goto("/#system-checks");
    const medium = page.getByRole("button", { name: "Medium" });
    await medium.click(); await page.getByRole("button", { name: "Review selected checks" }).click();
    const start = page.getByRole("button", { name: "Confirm and run reviewed checks" });
    await expect(start).toBeDisabled();
    await page.getByRole("button", { name: "Retry check service availability" }).click();
    await expect(start).toBeEnabled(); await expect(medium).toHaveAttribute("aria-pressed", "true");
    await expect(page.getByText(/Confirm to submit once/)).toBeVisible();
    await expect(page.getByText(/HTTP 503/)).toHaveCount(0);
    expect(ownerReads).toBe(2); expect(writes).toEqual([]);
  });

  test("malformed initial check report fails closed and explicit GET retry recovers", async ({ page }) => {
    const writes = []; let reads = 0;
    page.on("request", request => { if (!["GET", "HEAD", "OPTIONS"].includes(request.method())) writes.push(request.url()); });
    await page.route("**/api/v1/check-runs", route => {
      reads++;
      return route.fulfill({ json: reads === 1 ?
        { run_id: 1, status: "running", planned: [1], results: [{ id: 1, pass: true, skipped: false, supported: "yes" }] } :
        { run_id: 1, status: "running", planned: [1], results: [{ id: 1, pass: true, skipped: false, supported: true }] } });
    });
    await page.goto("/#system-checks");
    await expect(page.locator(".check-report")).toHaveCount(0);
    await expect(page.getByRole("button", { name: "Cancel run" })).toHaveCount(0);
    await page.getByRole("button", { name: "Retry check report" }).click();
    await expect(page.locator(".check-report")).toContainText("PASS");
    await expect(page.getByRole("button", { name: "Cancel run" })).toBeEnabled();
    await expect(page.locator('#safety-controls button', { hasText: "ABORT ALL" })).toBeVisible();
    expect(reads).toBe(2); expect(writes).toEqual([]);
  });

  test("history renders a chart and export links", async ({ page }) => {
    await page.goto("/#history");
    await expect(page.locator("canvas.chart-canvas")).toBeAttached();
    await expect(page.locator('a[href*="format=csv"]')).toBeAttached();
    await expect(page.locator('a[href*="format=json"]')).toBeAttached();
  });
});
