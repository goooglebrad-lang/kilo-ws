const { test, expect } = require("@playwright/test");
const path = require("path");

const storageKey = "watering.owner.intent.v1";
const authorityId = "a".repeat(32);
const zone = { id: "1", vc_serial: 1, pc_serial: 2147483649, soil_serial: 1,
  outlet: 0, plant_count: 4, network: 2, policy: 1, basis: 1,
  dose_ul: "50000", volume_limit_ul: "1000000", max_runtime_us: "60000000" };
const view = (overrides = {}) => ({ id: "19", zone_id: "1", phase: 2, outcome: 0,
  requested_ul: "200000", common_meter_ul: null, uncertain_ul: null,
  authority: authorityId, client_key: "1".repeat(32), effective_revision: "7", ...overrides });
const readinessView = (selected, patch = {}) => ({ readable: true, effective_revision: "7", observed_at_us: "1000000",
  eligibility_complete: false, admission_eligible: false, global_ready: false, reasons: [],
  selected_zone: selected ? { zone_id: selected, reasons: [] } : null, ...patch });

async function setup(page, handler) {
  const calls = [];
  let requested, readinessSample = 1000000;
  await page.route("**/*", async route => {
    const request = route.request();
    const url = new URL(request.url());
    if (!url.pathname.startsWith("/api/v1/")) {
      return route.fulfill({ contentType: "text/html", body: '<div id="watering-content"></div>' });
    }
    const call = { path: url.pathname.replace("/api/v1", "") + url.search,
      method: request.method(), body: request.postDataJSON() };
    calls.push(call);
    if (call.path === "/operations/start") requested = call.body;
    const custom = handler && await handler(call, route);
    if (custom === false) return;
    let body = custom;
    if (!body) {
      if (call.path === "/config/owner") body = { available: true, ready: true, durable: true, revision: "7" };
      else if (call.path === "/operations/authority") body = { identity: authorityId };
      else if (call.path.startsWith("/control/readiness")) body = readinessView(url.searchParams.get("zone_id"),
        { observed_at_us: String(++readinessSample) });
      else if (call.path.startsWith("/config/owner/zones?")) body = { revision: "7", zones: [zone], next_offset: null };
      else if (call.path.startsWith("/operations?id=")) body = view({ id: url.searchParams.get("id"),
        client_key: requested?.idempotency_key || "1".repeat(32), zone_id: requested?.zone_id || "1",
        effective_revision: requested?.expected_revision || "7" });
      else if (call.path === "/operations/start") body = view({ client_key: call.body.idempotency_key,
        zone_id: call.body.zone_id, effective_revision: call.body.expected_revision });
      else body = { stop_requested: true, abort_requested: true, completion: "pending", effective_revision: "7" };
    }
    await route.fulfill({ json: body });
  });
  await page.goto("http://127.0.0.1:8080/watering-test");
  await mount(page);
  return calls;
}

async function mount(page) {
  for (const script of ["i18n.js", "api.js", "sections/watering.js"]) {
    await page.addScriptTag({ path: path.join(__dirname, "..", "js", script) });
  }
  await page.evaluate(() => loadWatering());
  await expect(page.getByLabel("Commissioned zone")).toBeVisible();
}

async function selectZone(page) {
  await expect(page.getByLabel("Commissioned zone").locator("option")).toHaveCount(2);
  await page.getByLabel("Commissioned zone").selectOption("1");
}

test("START persists before first send; lost response and reload retry the exact body and key", async ({ page }) => {
  let persisted;
  let attempts = 0;
  const calls = await setup(page, async (call, route) => {
    if (call.path === "/operations/start") {
      persisted = await page.evaluate(key => JSON.parse(localStorage.getItem(key)), storageKey);
      if (++attempts === 1) { await route.abort("failed"); return false; }
    }
  });
  await selectZone(page);
  await page.getByRole("button", { name: "Start now", exact: true }).click();
  await expect(page.getByRole("alert")).toContainText("Retained START intent");
  const first = calls.find(c => c.path === "/operations/start").body;
  expect(persisted.body).toEqual(first);
  expect(first).toEqual({ zone_id: "1", expected_revision: "7", idempotency_key: expect.stringMatching(/^[a-f0-9]{32}$/) });
  expect(calls.filter(c => c.path === "/operations/start")).toHaveLength(1);
  await page.reload();
  await mount(page);
  await expect(page.getByRole("button", { name: "Start now", exact: true })).toBeDisabled();
  expect(calls.filter(c => c.path === "/operations/start")).toHaveLength(1);
  await page.getByRole("button", { name: "Retry retained START" }).click();
  await expect(page.getByLabel("Selected operation ID")).toHaveValue("19");
  expect(calls.filter(c => c.path === "/operations/start").map(c => c.body)).toEqual([first, first]);
});

test("explicit selection and arm use the reviewed string revision; no legacy mutations", async ({ page }) => {
  const calls = await setup(page);
  await expect(page.getByRole("button", { name: "Start now", exact: true })).toBeDisabled();
  await page.getByRole("button", { name: "Arm this revision" }).click();
  await expect(page.getByRole("alert")).toContainText("Arm acknowledged");
  expect(calls.find(c => c.path === "/control/arm").body).toEqual({ expected_revision: "7" });
  expect(calls.some(c => c.path.startsWith("/watering/"))).toBe(false);
  await expect(page.getByText("Legacy watering editors do not apply here", { exact: false })).toBeVisible();
});

test("STOP and global ABORT remain independent of invalid forms and never auto-arm", async ({ page }) => {
  const calls = await setup(page);
  await page.getByLabel("Selected operation ID").fill("18446744073709551614");
  await page.getByRole("button", { name: "Stop", exact: true }).click();
  await expect(page.getByRole("alert")).toContainText("completion pending");
  expect(calls.find(c => c.path === "/operations/stop").body).toEqual({ id: "18446744073709551614" });
  await page.getByLabel("Selected operation ID").fill("invalid");
  await page.getByRole("button", { name: "Abort", exact: true }).click();
  await expect(page.getByRole("alert")).toContainText("Global ABORT requested");
  expect(calls.find(c => c.path === "/operations/abort").body).toEqual({});
  expect(calls.some(c => /arm|resume|revoke|clear/.test(c.path))).toBe(false);
});

test("HTTP rejection shows backend reason, retains intent and never starts fresh automatically", async ({ page }) => {
  const calls = await setup(page, async (call, route) => {
    if (call.path === "/operations/start") {
      await route.fulfill({ status: 409, json: { error: "invalid_state", ready: false } }); return false;
    }
  });
  await selectZone(page);
  await page.getByRole("button", { name: "Start now", exact: true }).click();
  await expect(page.getByRole("alert")).toContainText("invalid_state");
  await page.getByRole("button", { name: "Retry retained START" }).click();
  await expect.poll(() => calls.filter(c => c.path === "/operations/start").length).toBe(2);
  const starts = calls.filter(c => c.path === "/operations/start");
  expect(starts[1].body).toEqual(starts[0].body);
  expect(await page.evaluate(key => !!localStorage.getItem(key), storageKey)).toBe(true);
});

test("stale operation read cannot overwrite a later selected operation", async ({ page }) => {
  let release;
  const delayed = new Promise(resolve => { release = resolve; });
  const calls = await setup(page, async call => {
    if (call.path === "/operations?id=1") { await delayed; return view({ id: "1", phase: 10, outcome: 1 }); }
    if (call.path === "/operations?id=2") return view({ id: "2", phase: 10, outcome: 4 });
  });
  await page.getByLabel("Selected operation ID").fill("1");
  await page.getByRole("button", { name: "Read operation" }).click();
  await expect.poll(() => calls.some(c => c.path === "/operations?id=1")).toBe(true);
  await page.getByLabel("Selected operation ID").fill("2");
  await page.getByRole("button", { name: "Read operation" }).click();
  await expect(page.getByRole("status")).toContainText("Uncertain");
  release();
  await expect(page.getByRole("status")).not.toContainText("Completed");
});

test("terminal is not success and common-meter measurement is not requested or destination volume", async ({ page }) => {
  await setup(page, call => call.path.startsWith("/operations?id=") ?
    view({ phase: 10, outcome: 3, common_meter_ul: "1234", uncertain_ul: "500" }) : null);
  await page.getByLabel("Selected operation ID").fill("19");
  await page.getByRole("button", { name: "Read operation" }).click();
  const status = page.getByRole("status");
  await expect(status).toContainText("Terminal: Failed");
  await expect(status).toContainText("Requested (uL): 200000");
  await expect(status).toContainText("Measured at common meter, not destination (uL): 1234");
  await expect(status).toContainText("Uncertain volume (uL): 500");
  await expect(status).not.toContainText("Completed");
});

test("zone editor preserves the loaded CAS revision after a configuration refresh", async ({ page }) => {
  let revision = "7";
  const calls = await setup(page, call => {
    if (call.path === "/config/owner") return { available: true, ready: true, durable: true, revision };
    if (call.path.startsWith("/config/owner/zones?")) return { revision, zones: [zone], next_offset: null };
  });
  await selectZone(page);
  await page.locator("summary").click();
  await page.getByRole("button", { name: "Load selected zone for editing" }).click();
  revision = "8";
  await page.getByRole("button", { name: "Refresh owner configuration" }).click();
  await expect(page.getByText("Configuration revision: 8", { exact: true })).toBeVisible();
  await page.getByRole("button", { name: "Save zone at loaded revision" }).click();
  await expect.poll(() => calls.some(c => c.path === "/config/owner/zones")).toBe(true);
  expect(calls.find(c => c.path === "/config/owner/zones").body).toEqual({ expected_revision: "7", zone });
});

test("zone pagination pins every page to one owner revision", async ({ page }) => {
  const calls = await setup(page, call => {
    if (call.path.startsWith("/config/owner/zones?")) {
      const second = call.path.includes("offset=4");
      return { revision: "7", next_offset: second ? null : 4,
        zones: second ? [{ ...zone, id: "5" }] : [1, 2, 3, 4].map(id => ({ ...zone, id: String(id) })) };
    }
  });
  await expect(page.getByLabel("Commissioned zone").locator("option")).toHaveCount(6);
  expect(calls.filter(c => c.path.startsWith("/config/owner/zones?")).map(c => c.path)).toEqual([
    "/config/owner/zones?offset=0&expected_revision=7", "/config/owner/zones?offset=4&expected_revision=7",
  ]);
});

test("blocked browser storage prevents START but not ABORT", async ({ page }) => {
  const calls = await setup(page);
  await selectZone(page);
  await page.evaluate(() => { Storage.prototype.setItem = () => { throw new Error("storage blocked"); }; });
  await page.getByRole("button", { name: "Start now", exact: true }).click();
  await expect(page.getByRole("alert")).toContainText("storage blocked");
  expect(calls.some(c => c.path === "/operations/start")).toBe(false);
  await page.getByRole("button", { name: "Abort", exact: true }).click();
  await expect.poll(() => calls.some(c => c.path === "/operations/abort")).toBe(true);
});

test("owner configuration failure leaves emergency controls usable, without legacy fallback", async ({ page }) => {
  const calls = await setup(page, async (call, route) => {
    if (call.path === "/config/owner") {
      await route.fulfill({ status: 503, json: { error: "storage_failure" } }); return false;
    }
  });
  await page.getByRole("button", { name: "Abort", exact: true }).click();
  await expect.poll(() => calls.some(c => c.path === "/operations/abort")).toBe(true);
  expect(calls.some(c => c.path === "/config/watering")).toBe(false);
});

for (const lateStatus of [200, 400, 409]) {
  test("late START " + lateStatus + " cannot overwrite the next retained request", async ({ page }) => {
    let release, starts = 0;
    const delayed = new Promise(resolve => { release = resolve; });
    const calls = await setup(page, async (call, route) => {
      if (call.path !== "/operations/start") return;
      const count = ++starts;
      if (count === 1) {
        await delayed;
        await route.fulfill({ status: lateStatus, json: lateStatus === 200 ?
          view({ client_key: call.body.idempotency_key }) : { error: "invalid_state" } });
        return false;
      }
      if (count === 2) return view({ client_key: call.body.idempotency_key, phase: 10, outcome: 1 });
      await route.abort("failed"); return false;
    });
    await selectZone(page);
    await page.getByRole("button", { name: "Start now", exact: true }).click();
    await expect.poll(() => calls.filter(c => c.path === "/operations/start").length).toBe(1);
    await page.evaluate(() => loadWatering());
    await page.getByRole("button", { name: "Retry retained START" }).click();
    await expect(page.getByRole("button", { name: "New request after terminal result or rejection" })).toBeEnabled();
    await page.getByRole("button", { name: "New request after terminal result or rejection" }).click();
    await selectZone(page);
    await page.getByRole("button", { name: "Start now", exact: true }).click();
    await expect(page.getByRole("alert")).toContainText("Retained START intent");
    const second = await page.evaluate(key => localStorage.getItem(key), storageKey);
    const firstKey = calls.filter(c => c.path === "/operations/start")[0].body.idempotency_key;
    const oldResponse = page.waitForResponse(response => response.url().endsWith("/api/v1/operations/start") &&
      response.request().postDataJSON().idempotency_key === firstKey);
    release();
    await (await oldResponse).finished();
    await page.evaluate(() => new Promise(resolve => requestAnimationFrame(resolve)));
    expect(await page.evaluate(key => localStorage.getItem(key), storageKey)).toBe(second);
    expect(calls.filter(c => c.path === "/operations/start")[0].body.idempotency_key)
      .not.toBe(JSON.parse(second).body.idempotency_key);
  });
}

for (const [name, mismatch] of Object.entries({ zone: { zone_id: "2" }, revision: { effective_revision: "8" },
  key: { client_key: "2".repeat(32) }, authority: { authority: "b".repeat(32) },
  nullAuthority: { authority: null }, missingAuthority: { authority: undefined }, missingKey: { client_key: undefined } })) {
  test("reused ID with wrong " + name + " remains unresolved and cannot receive targeted STOP", async ({ page }) => {
    const calls = await setup(page, call => call.path.startsWith("/operations?id=") ? view({ phase: 10, outcome: 1, ...mismatch }) : null);
    const raw = JSON.stringify({ authority: authorityId, id: "19", body: {
      zone_id: "1", expected_revision: "7", idempotency_key: "1".repeat(32),
    } });
    await page.evaluate(({ key, raw }) => { localStorage.setItem(key, raw); return loadWatering(); }, { key: storageKey, raw });
    await expect(page.getByRole("status")).toContainText("provenance is missing or changed");
    await expect(page.getByRole("button", { name: "Retry retained START" })).toBeDisabled();
    await expect(page.getByRole("button", { name: "New request after terminal result or rejection" })).toBeDisabled();
    await page.getByRole("button", { name: "Stop", exact: true }).click();
    await expect(page.getByRole("alert")).toContainText("provenance is missing or changed");
    expect(calls.some(c => c.path === "/operations/stop")).toBe(false);
    await page.getByRole("button", { name: "Abort", exact: true }).click();
    await expect.poll(() => calls.some(c => c.path === "/operations/abort")).toBe(true);
    expect(await page.evaluate(key => localStorage.getItem(key), storageKey)).toBe(raw);
  });
}

test("changed current authority prevents retry POST while preserving exact retained intent", async ({ page }) => {
  let changed = false;
  const calls = await setup(page, async (call, route) => {
    if (call.path === "/operations/start") { await route.abort("failed"); return false; }
    if (changed && call.path === "/operations/authority") return { identity: "b".repeat(32) };
  });
  await selectZone(page);
  await page.getByRole("button", { name: "Start now", exact: true }).click();
  await expect(page.getByRole("alert")).toContainText("Retained START intent");
  const raw = await page.evaluate(key => localStorage.getItem(key), storageKey);
  changed = true;
  await page.getByRole("button", { name: "Retry retained START" }).click();
  await expect(page.getByRole("status")).toContainText("provenance is missing or changed");
  expect(calls.filter(c => c.path === "/operations/start")).toHaveLength(1);
  expect(await page.evaluate(key => localStorage.getItem(key), storageKey)).toBe(raw);
});

test("legacy intent with no authority is never assigned today's authority or resolved", async ({ page }) => {
  const calls = await setup(page, call => call.path.startsWith("/operations?id=") ? view({ phase: 10, outcome: 1 }) : null);
  const raw = JSON.stringify({ id: "19", terminal: true, body: {
    zone_id: "1", expected_revision: "7", idempotency_key: "1".repeat(32),
  } });
  await page.evaluate(({ key, raw }) => { localStorage.setItem(key, raw); return loadWatering(); }, { key: storageKey, raw });
  await expect(page.getByRole("status")).toContainText("provenance is missing or changed");
  await expect(page.getByRole("button", { name: "Retry retained START" })).toBeDisabled();
  await expect(page.getByRole("button", { name: "New request after terminal result or rejection" })).toBeDisabled();
  await page.getByRole("button", { name: "Stop", exact: true }).click();
  await expect(page.getByRole("alert")).toContainText("provenance is missing or changed");
  expect(calls.some(c => c.path === "/operations/stop" || c.path === "/operations/start")).toBe(false);
  expect(await page.evaluate(key => localStorage.getItem(key), storageKey)).toBe(raw);
});

test("known global and zone admission blockers disable only new START and show stable diagnostic codes", async ({ page }) => {
  const calls = await setup(page, call => call.path.startsWith("/control/readiness") ? readinessView(
    new URL("http://wc" + call.path).searchParams.get("zone_id"), {
      reasons: [{ code: "run_not_owned", scope: "global", impact: "admission" },
        { code: "budget_not_ready", scope: "global", impact: "admission" }],
      selected_zone: call.path.includes("zone_id=") ? { zone_id: "1", reasons: [
        { code: "zone_disarmed", scope: "zone", impact: "admission" }] } : null,
    }) : null);
  await selectZone(page);
  const diagnostics = page.getByLabel("Known readiness diagnostics");
  await expect(diagnostics).toContainText("zone: zone_disarmed");
  await expect(diagnostics).toContainText("global: run_not_owned");
  await expect(diagnostics).toContainText("global: budget_not_ready");
  await expect(page.getByRole("button", { name: "Start now", exact: true })).toBeDisabled();
  await expect(page.getByRole("button", { name: "Arm this revision" })).toBeEnabled();
  await page.getByLabel("Selected operation ID").fill("19");
  await page.getByRole("button", { name: "Read operation" }).click();
  await page.getByRole("button", { name: "Stop", exact: true }).click();
  await expect(page.getByRole("alert")).toContainText("completion pending");
  await page.getByRole("button", { name: "Abort", exact: true }).click();
  await expect.poll(() => calls.some(c => c.path === "/operations/abort")).toBe(true);
  expect(calls.some(c => c.path === "/operations/start")).toBe(false);
});

test("unknown eligibility and scoped clock-invalid diagnostics do not prohibit manual monotonic START", async ({ page }) => {
  await setup(page, call => call.path.startsWith("/control/readiness") ? readinessView(
    new URL("http://wc" + call.path).searchParams.get("zone_id"), { clock_valid: false,
      reasons: [{ code: "clock_invalid", scope: "global", impact: "trigger_only" }] }) : null);
  await selectZone(page);
  await expect(page.getByLabel("Known readiness diagnostics")).toContainText("global: clock_invalid");
  await expect(page.getByLabel("Known readiness diagnostics")).toContainText("Eligibility remains incomplete, not permission");
  await expect(page.getByRole("button", { name: "Start now", exact: true })).toBeEnabled();
  await page.getByRole("button", { name: "Start now", exact: true }).click();
  await expect(page.getByLabel("Selected operation ID")).toHaveValue("19");
});

test("local freshness expiry and unchanged source samples inhibit new START without a POST", async ({ page }) => {
  await page.addInitScript(() => {
    window.readinessNow = 1000;
    Object.defineProperty(performance, "now", { value: () => window.readinessNow });
  });
  const calls = await setup(page, call => call.path.startsWith("/control/readiness") ?
    readinessView(new URL("http://wc" + call.path).searchParams.get("zone_id")) : null);
  await selectZone(page);
  await expect(page.getByRole("button", { name: "Start now", exact: true })).toBeEnabled();
  await page.evaluate(() => { window.readinessNow = 7000; });
  await selectZone(page);
  await expect(page.getByRole("button", { name: "Start now", exact: true })).toBeDisabled();
  await expect(page.getByLabel("Known readiness diagnostics")).toContainText("snapshot missing, stale or mismatched");
  expect(calls.some(c => c.path === "/operations/start")).toBe(false);
  await expect(page.getByRole("button", { name: "Arm this revision" })).toBeEnabled();
});

test("readiness inhibitors preserve exact retained retry and explicit protective controls", async ({ page }) => {
  let inhibited = false, starts = 0;
  const calls = await setup(page, async (call, route) => {
    if (inhibited && call.path.startsWith("/control/readiness")) return readinessView(
      new URL("http://wc" + call.path).searchParams.get("zone_id"), { observed_at_us: "3000000",
        reasons: [{ code: "control_suspended", scope: "global", impact: "admission" }] });
    if (call.path === "/operations/start" && ++starts === 1) { await route.abort("failed"); return false; }
  });
  await selectZone(page);
  await page.getByRole("button", { name: "Start now", exact: true }).click();
  await expect(page.getByRole("alert")).toContainText("Retained START intent");
  const body = calls.find(c => c.path === "/operations/start").body;
  inhibited = true; await selectZone(page);
  await expect(page.getByLabel("Known readiness diagnostics")).toContainText("control_suspended");
  await page.getByRole("button", { name: "Retry retained START" }).click();
  await expect(page.getByLabel("Selected operation ID")).toHaveValue("19");
  expect(calls.filter(c => c.path === "/operations/start").map(c => c.body)).toEqual([body, body]);
  await page.getByRole("button", { name: "Stop", exact: true }).click();
  await expect(page.getByRole("alert")).toContainText("completion pending");
  await page.getByRole("button", { name: "Abort", exact: true }).click();
  await expect.poll(() => calls.some(c => c.path === "/operations/abort")).toBe(true);
});
