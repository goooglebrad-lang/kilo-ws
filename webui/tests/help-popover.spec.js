const { test, expect } = require("@playwright/test");
const path = require("node:path");

test("real helper exposes long help without blocking STOP or mutating state", async ({ page }) => {
  await page.setViewportSize({ width: 320, height: 240 });
  const mutations = [];
  page.on("request", request => {
    if (!["GET", "HEAD", "OPTIONS"].includes(request.method())) mutations.push(request.url());
  });
  await page.setContent('<main><div class="card-head"><h3>Legacy help</h3><button id="help">?</button></div><button id="next">Next</button></main><footer class="bottom-bar"><button id="stop">STOP</button></footer>');
  await page.addStyleTag({ path: path.join(__dirname, "..", "style.css") });
  await page.addStyleTag({ content: "body { zoom: 2; } .bottom-bar { position: sticky; bottom: 0; }" });
  await page.addScriptTag({ path: path.join(__dirname, "..", "js/components/help-popover.js") });
  await page.evaluate(() => {
    window.stopClicks = 0;
    document.querySelector("#stop").addEventListener("click", () => { window.stopClicks++; });
    attachHelp(document.querySelector("#help"), "Long help ".repeat(150) + "END OF HELP");
  });
  const trigger = page.locator("#help");
  await trigger.focus();
  await page.keyboard.press("Enter");
  const pop = page.locator(".help-popover");
  await expect(pop).toBeVisible();
  await expect(trigger).toHaveAttribute("aria-describedby", await pop.getAttribute("id"));
  expect(await pop.evaluate(el => el.scrollHeight === el.clientHeight && el.textContent.endsWith("END OF HELP"))).toBe(true);
  await page.evaluate(() => window.scrollTo(0, document.querySelector(".help-popover").getBoundingClientRect().bottom + window.scrollY - innerHeight + 40));
  await expect(pop).toBeVisible();
  const box = await pop.boundingBox();
  expect(box.width).toBeLessThanOrEqual(320);
  await page.locator("#stop").click();
  await expect(pop).toHaveCount(0);
  await expect(page.locator("#stop")).toBeFocused();
  expect(await page.evaluate(() => window.stopClicks)).toBe(1);
  await trigger.focus();
  await page.keyboard.press("Space");
  await expect(pop).toBeVisible();
  await page.keyboard.press("Tab");
  await expect(pop).toHaveCount(0);
  await expect(page.locator("#next")).toBeFocused();
  expect(mutations).toEqual([]);
});

test("mounted legacy cards expose contextual local help without changing edits", async ({ page }) => {
  const requests = [];
  page.on("request", request => requests.push(request.url()));
  await page.setContent('<main><div id="mode"></div><div id="schedule"></div><div id="lanes"></div></main><button id="stop">STOP</button>');
  for (const script of ["i18n.js", "components/help-popover.js", "components/watering-mode.js", "components/schedule.js", "components/lane-control.js"]) {
    await page.addScriptTag({ path: path.join(__dirname, "..", "js", script) });
  }
  await page.evaluate(() => {
    renderWateringMode(document.querySelector("#mode"), { mode: "portion", humidity_target_pct: 50, portion_ml: 40 }, () => { throw Error("save"); });
    renderSchedule(document.querySelector("#schedule"), { period: "day", start_time: "08:00", frequency_times: 1, frequency_per_days: 2 }, () => { throw Error("save"); });
    renderLaneControl(document.querySelector("#lanes"), [{ id: 1, valve: "V01", volume_ml: 20, time: "09:00", status: "ok" }, { id: 2, valve: "V02", volume_ml: 30, time: "10:00", status: "ok" }], () => { throw Error("save"); });
  });
  const draft = page.locator("#lane-1-vol");
  await draft.fill("77");
  await draft.evaluate(el => { window.originalHelpDraft = el; });
  for (const [name, text] of [["Help: watering mode", "humidity target"], ["Help: legacy schedule", "22:00"], ["Help: line #1 (V01)", "valve"], ["Help: line #2 (V02)", "valve"]]) {
    await page.getByRole("button", { name, exact: true }).focus();
    await page.keyboard.press("Enter");
    await expect(page.getByRole("tooltip")).toContainText(text);
  }
  await page.evaluate(() => setLocale("ru"));
  await expect(page.getByRole("tooltip")).toHaveCount(0);
  for (const name of ["Справка: режим полива", "Справка: прежнее расписание", "Справка: линия #1 (V01)", "Справка: линия #2 (V02)"])
    await expect(page.getByRole("button", { name, exact: true })).toHaveCount(1);
  await page.getByRole("button", { name: "Справка: линия #1 (V01)" }).click();
  await expect(page.getByRole("tooltip")).toContainText("клапан");
  await expect(draft).toHaveValue("77");
  await page.locator("#stop").focus();
  await expect(page.locator("#stop")).toBeFocused();
  await expect(page.getByRole("tooltip")).toHaveCount(0);
  await page.evaluate(() => setLocale("en"));
  await expect(page.getByRole("button", { name: "Help: line #1 (V01)", exact: true })).toHaveCount(1);
  await expect(draft).toHaveValue("77");
  expect(await draft.evaluate(el => el === window.originalHelpDraft)).toBe(true);
  expect(requests).toEqual([]);
});

test("mounted owner help updates names across locales without rebuilding the draft", async ({ page }) => {
  const mutations = [];
  await page.route("**/*", async route => {
    const request = route.request(), url = new URL(request.url());
    if (!url.pathname.startsWith("/api/v1/")) return route.fulfill({ contentType: "text/html", body: '<div id="watering-content"></div><button id="stop">STOP</button>' });
    if (request.method() !== "GET") mutations.push(url.pathname);
    const zone = { id: "1", vc_serial: 1, pc_serial: 2147483649, soil_serial: 1, outlet: 0, plant_count: 4, network: 2, policy: 1, basis: 1,
      dose_ul: "50000", volume_limit_ul: "1000000", max_runtime_us: "60000000", manual_dose_ul: "0", manual_basis: 0, manual_max_runtime_us: "0",
      recurrence: { kind: 1, weekday_mask: 0, n_days: 0, day_of_month: 0, anchor_epoch: "0", hour: 8, minute: 0, window_minutes: 60, start_count: 1,
        extra_hour_1: 0, extra_minute_1: 0, extra_hour_2: 0, extra_minute_2: 0, extra_hour_3: 0, extra_minute_3: 0 } };
    let body = {};
    if (url.pathname.endsWith("/config/owner")) body = { available: true, ready: true, durable: true, revision: "7" };
    else if (url.pathname.endsWith("/config/owner/zones")) body = { revision: "7", zones: [zone], next_offset: null };
    else if (url.pathname.endsWith("/control/readiness")) body = { readable: true, effective_revision: "7", observed_at_us: "1000000", eligibility_complete: false, admission_eligible: false, global_ready: false, reasons: [], selected_zone: null };
    else if (url.pathname.endsWith("/operations/authority")) body = { identity: "a".repeat(32) };
    await route.fulfill({ json: body });
  });
  await page.goto("http://127.0.0.1:8080/help-owner");
  for (const script of ["i18n.js", "api.js", "components/help-popover.js", "sections/watering.js"])
    await page.addScriptTag({ path: path.join(__dirname, "..", "js", script) });
  await page.evaluate(() => loadWatering());
  await expect(page.getByLabel("Commissioned zone").locator("option")).toHaveCount(2);
  await page.getByLabel("Commissioned zone").selectOption("1");
  await page.getByRole("button", { name: "Load selected zone for editing" }).click();
  const draft = page.getByLabel("Dose (uL, according to basis)");
  await draft.fill("12345");
  await draft.evaluate(el => { window.originalHelpDraft = el; });
  await page.getByRole("button", { name: "Help: zone recurrence" }).click();
  await expect(page.getByRole("tooltip")).toContainText("does not forecast moisture windows or doses");
  await page.evaluate(() => setLocale("ru"));
  await expect(page.getByRole("tooltip")).toHaveCount(0);
  await expect(page.getByRole("button", { name: "Справка: политика зоны и основа дозы" })).toHaveCount(1);
  const recurrence = page.getByRole("button", { name: "Справка: повторение зоны" });
  await recurrence.click();
  await expect(page.getByRole("tooltip")).toContainText("не прогнозирует окна или дозы по влажности");
  await page.keyboard.press("Escape");
  await page.evaluate(() => setLocale("en"));
  await expect(page.getByRole("button", { name: "Help: zone policy and dose basis" })).toHaveCount(1);
  await expect(page.getByRole("button", { name: "Help: zone recurrence" })).toHaveCount(1);
  await expect(draft).toHaveValue("12345");
  expect(await draft.evaluate(el => el === window.originalHelpDraft)).toBe(true);
  await page.locator("#stop").focus();
  await expect(page.locator("#stop")).toBeFocused();
  expect(mutations).toEqual([]);
});
