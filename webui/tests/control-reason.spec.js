const { test, expect } = require("@playwright/test");

const base = { pc_serial: 1, vc_serial: 1, outlet: 0, plant_count: 2, enabled: 1,
  manual_dose_ul: "50000", manual_basis: 1, manual_max_runtime_us: "60000000", volume_limit_ul: "1000000" };
const cases = [
  [{ outlet_mask: 0 }, "control_irg_reason_projection_malformed"],
  [{ manual_dose_ul: 10 }, "control_irg_reason_projection_malformed"],
  [{ plant_count: 0 }, "control_irg_reason_no_flowers"],
  [{ manual_dose_ul: "0" }, "control_irg_reason_no_dose"],
  [{ manual_max_runtime_us: "0" }, "control_irg_reason_no_runtime"],
  [{ volume_limit_ul: "0" }, "control_irg_reason_no_volume"],
  [{ enabled: 0 }, "control_irg_reason_disabled"],
  [{ manual_dose_ul: undefined, manual_basis: undefined, manual_max_runtime_us: undefined }, "control_irg_reason_projection_unsupported"],
  [{ outlet_mask: 3 }, "control_irg_reason_grouped"],
];

for (const locale of ["en", "ru"]) {
  test(`disabled IRG reasons are described and keyboard discoverable (${locale})`, async ({ page }) => {
    const writes = [];
    await page.route("**/*", async route => {
      const request = route.request(), url = new URL(request.url());
      if (!['GET', 'HEAD', 'OPTIONS'].includes(request.method())) {
        writes.push(url.pathname);
        return route.fulfill({ json: { abort_requested: true } });
      }
      if (url.pathname === "/api/v1/config/owner") return route.fulfill({ json: { attached: true, available: true, durable: true, revision: "7" } });
      if (url.pathname === "/api/v1/control/run") return route.fulfill({ json: { state_unavailable: false, run: { phase: "open", owned: true, revoked: false, closed: false, config_revision: "7", close: { desired_enable_on_restart: false } } } });
      if (url.pathname === "/api/v1/config/owner/zones") {
        const offset = Number(url.searchParams.get("offset"));
        const zones = cases.map(([patch], i) => ({ ...base, ...patch, id: String(i + 1), pc_serial: i + 1 })).slice(offset, offset + 4);
        return route.fulfill({ json: { available: true, revision: "7", offset, total: cases.length,
          next_offset: offset + zones.length === cases.length ? null : offset + zones.length, zones } });
      }
      return route.continue();
    });
    await page.goto("/#dashboard");
    await page.evaluate(value => setLocale(value), locale);
    await page.locator('.app-nav a[data-route="control"]').click();
    const buttons = page.locator('.control-irg button[aria-describedby]');
    await expect(buttons).toHaveCount(cases.length);
    for (const language of [locale, locale === "en" ? "ru" : "en", locale]) {
      await page.evaluate(async value => { setLocale(value); await loadControl(); }, language);
      await expect(buttons).toHaveCount(cases.length);
      for (let i = 0; i < cases.length; i++) {
        const button = buttons.nth(i), id = `control-irg-reason-${i}`;
        const reason = page.locator(`[id="${id}"]`);
        await expect(button).toBeDisabled();
        await expect(button).toHaveAttribute("aria-describedby", id);
        await expect(reason).toHaveCount(1);
        await expect(reason).toBeVisible();
        await expect(reason).toHaveAttribute("tabindex", "0");
        const text = await page.evaluate(key => t(key), cases[i][1]);
        await expect(reason).toContainText(text);
        await expect(button).toHaveAccessibleDescription(await reason.textContent());
      }
    }
    await page.evaluate(() => document.activeElement.blur());
    const visited = new Set();
    for (let i = 0; i < 120 && visited.size < cases.length; i++) {
      await page.keyboard.press("Tab");
      const id = await page.evaluate(() => document.activeElement.id);
      if (id.startsWith("control-irg-reason-")) visited.add(id);
      expect(await page.evaluate(() => document.activeElement.matches('.control-irg button:disabled'))).toBe(false);
    }
    expect(visited.size).toBe(cases.length);
    expect(writes).toEqual([]);
    await page.locator("#safety-controls button").click();
    expect(writes).toEqual(["/api/v1/operations/abort"]);
  });
}
