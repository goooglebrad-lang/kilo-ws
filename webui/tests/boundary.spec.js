const { test, expect } = require("@playwright/test");
const path = require("path");

async function setup(page, script) {
  await page.setContent('<div id="root"></div>');
  await page.evaluate(() => {
    window.t = (key) => key;
    window.calls = [];
    window.postJson = async (url, body) => { window.calls.push({ url, body }); };
    window.loadConfiguration = async () => {};
    window.report = (error) => { throw error; };
  });
  await page.addScriptTag({ path: path.join(__dirname, "..", "js", script) });
}

test("WiFi preserves an untouched secret and requires an explicit clear", async ({ page }) => {
  await setup(page, "sections/configuration.js");
  await page.evaluate(() => {
    window.postJson = async (url, body) => {
      window.calls.push({ url, body });
      return { ssid: body.ssid, passphrase_set: body.passphrase !== "", revision: body.expected_revision + 1,
        persistence_scope: "ephemeral", write_fenced: false, system_fault: false,
        state: "connected", status: "disconnected", url: "" };
    };
    renderProvisioning(document.querySelector("#root"), { ssid: "old", passphrase_set: true, revision: 7 });
  });
  const root = page.locator("#root");
  await root.locator('input:not([type])').fill("new");
  const save = root.getByRole("button", { name: "config_wifi_save", exact: true });
  await save.click();
  expect(await page.evaluate(() => window.calls)).toEqual([{ url: "/config/network", body: { ssid: "new", expected_revision: 7 } }]);
  await root.locator('input[type="checkbox"]').check();
  await root.locator('input[type="password"]').fill("secret");
  await save.click();
  await expect(root.locator('[role="alert"]')).toHaveText("config_wifi_clear_conflict");
  expect(await page.evaluate(() => window.calls.length)).toBe(1);
  await root.locator('input[type="password"]').fill("");
  await save.click();
  expect(await page.evaluate(() => window.calls[1])).toEqual({ url: "/config/network", body: { ssid: "new", passphrase: "", expected_revision: 8 } });
});

test("WiFi requires a revision; unknown credential state still preserves the secret", async ({ page }) => {
  await setup(page, "sections/configuration.js");
  await page.evaluate(() => {
    renderProvisioning(document.querySelector("#root"), null);
  });
  const root = page.locator("#root");
  const save = root.getByRole("button", { name: "config_wifi_save", exact: true });
  await expect(save).toBeDisabled();
  expect(await page.evaluate(() => window.calls)).toEqual([]);
  await page.evaluate(() => {
    window.postJson = async (url, body) => {
      window.calls.push({ url, body });
      return { ssid: body.ssid, revision: body.expected_revision + 1, passphrase_set: true,
        persistence_scope: "ephemeral", write_fenced: false, system_fault: false,
        state: "connected", status: "disconnected", url: "" };
    };
    renderProvisioning(document.querySelector("#root"), { ssid: "network", revision: 3 });
  });
  await save.click();
  expect(await page.evaluate(() => window.calls[0].body)).toEqual({ ssid: "network", expected_revision: 3 });
  await root.locator('input[type="password"]').fill("replacement");
  await save.click();
  expect(await page.evaluate(() => window.calls[1].body)).toEqual({ ssid: "network", passphrase: "replacement", expected_revision: 4 });
});

test("settings reject blank, fractional, nonfinite and out-of-range values", async ({ page }) => {
  await setup(page, "components/settings.js");
  await page.evaluate(() => renderSettings(document.querySelector("#root"), {
    battery_alarm_pct: 10, battery_warn_pct: 20, pressure_tolerance_pct: 5,
    pressure_alarm_pct: 10, flow_tolerance_pct: 5, temp_tolerance_mc: 1000,
    poll_period_ms: 100, timeout_ms: 200, retry_delay_ms: 0,
  }, (body) => window.calls.push(body)));
  const field = page.locator('#root input[type="number"]').first();
  for (const value of ["", "1.5", "101", "-1"]) {
    await field.fill(value);
    await page.locator("#root button").click();
    expect(await page.evaluate(() => window.calls)).toEqual([]);
  }
  await field.evaluate((input) => { input.value = "1e999"; });
  await page.locator("#root button").click();
  expect(await page.evaluate(() => window.calls)).toEqual([]);
  await field.fill("0");
  await page.locator("#root button").click();
  expect(await page.evaluate(() => window.calls[0].battery_alarm_pct)).toBe(0);
});

test("zone policy preserves monthly basis and rejects invalid numeric inputs", async ({ page }) => {
  await setup(page, "components/zone-config.js");
  await page.evaluate(() => renderZoneConfig(document.querySelector("#root"), { irrigation: [{
    kind: "vc", vc_serial: "VC-1", irrigation_mode: "volume", volume_ml: 20,
    target_moisture_pct: 50, max_duration_s: 60,
    schedule: { period: "specific", start_time: "07:30", weekday_mask: 42, interval_days: 23, interval_basis: "month" },
  }] }, (body) => window.calls.push(body), (op, body) => window.calls.push({ op, body })));
  const card = page.locator(".lane-card");
  const inputs = card.locator('input[type="number"]');
  for (const [index, value] of [[0, ""], [0, "0"], [0, "2147483648"], [1, "101"], [2, "1.5"], [3, "128"], [4, "256"]]) {
    const original = await inputs.nth(index).inputValue();
    await inputs.nth(index).fill(value);
    await card.locator("button").click();
    expect(await page.evaluate(() => window.calls)).toEqual([]);
    await inputs.nth(index).fill(original);
  }
  await inputs.nth(4).evaluate((input) => { input.value = "1e999"; });
  await card.locator("button").click();
  expect(await page.evaluate(() => window.calls)).toEqual([]);
  await inputs.nth(4).fill("23");
  await inputs.nth(0).fill("1e2");
  await card.locator('input[type="time"]').fill("");
  await card.locator("button").click();
  expect(await page.evaluate(() => window.calls)).toEqual([]);
  await card.locator('input[type="time"]').fill("07:30");
  await card.locator("button").click();
  expect(await page.evaluate(() => window.calls[0].volume_ml)).toBe(100);
  expect(await page.evaluate(() => window.calls[0].schedule)).toEqual({ period: "specific", start_time: "07:30", weekday_mask: 42, interval_days: 23, interval_basis: "month" });
  const editor = page.locator(".zone-editor");
  await editor.locator('input[type="number"]').nth(2).fill("257");
  await editor.locator("button").nth(1).click();
  expect(await page.evaluate(() => window.calls.length)).toBe(1);
  await editor.locator('input[type="number"]').nth(2).fill("1");
  await editor.locator("button").nth(1).click();
  expect(await page.evaluate(() => window.calls[1])).toEqual({ op: "remove", body: { pc: 1, line: 1, vc: 1 } });
});
