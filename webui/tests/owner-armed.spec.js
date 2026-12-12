const { test, expect } = require("@playwright/test");

/* Commissioned-owner browser fixture (armed, not yet admission-eligible). The
 * owner is provisioned disarmed by playwright.owner.config.js; this file adds a
 * zone and arms at revision 1 in beforeAll, then verifies the armed readiness
 * and owner views. Admission stays ineligible until flow observation is
 * qualified, so no real hydraulic operation is started here. */

const zone = { id: "0", pc_serial: 2147483649, vc_serial: 1, soil_serial: 1,
  outlet: 0, plant_count: 4, network: 2, policy: 1, basis: 1,
  dose_ul: "50000", volume_limit_ul: "1000000", max_runtime_us: "60000000",
  recurrence: { kind: 3, weekday_mask: 0, n_days: 1, day_of_month: 0,
    anchor_epoch: String((Math.floor(Date.now() / 86400000) + 366) * 86400),
    hour: 0, minute: 0, window_minutes: 60 } };

test.describe("commissioned owner (armed)", () => {
  test.beforeAll(async ({ request }) => {
    const added = await (await request.post("/api/v1/config/owner/zones", {
      data: { expected_revision: "0", zone },
    })).json();
    expect(added.revision).toBe("1");
    expect(added.id).toBe("1");
    await request.post("/api/v1/control/arm", { data: { expected_revision: "1" } });
  });

  test("readiness reports the armed zone and global readiness", async ({ request }) => {
    const readiness = await (await request.get("/api/v1/control/readiness?zone_id=1")).json();
    expect(readiness.selected_zone).toMatchObject({ zone_id: "1", armed: true });
    expect(readiness.global_ready).toBe(true);
    expect(readiness.busy).toBe(false);
  });

  test("watering reflects the commissioned, armed zone", async ({ page }) => {
    await page.goto("/#watering");
    await expect(page.getByLabel("Commissioned zone")).toBeAttached();
    await expect(page.getByRole("button", { name: "Start now", exact: true })).toBeAttached();
  });

  test("zone editor preserves an unsaved draft across a live refresh", async ({ page }) => {
    await page.goto("/#watering");
    await page.getByLabel("Commissioned zone").selectOption("1");
    await page.getByRole("button", { name: "Load selected zone for editing" }).click();
    const dose = page.getByLabel("Dose (uL, according to basis)");
    await dose.fill("60000");
    await expect(dose).toHaveValue("60000");
    await page.getByRole("button", { name: "Refresh queue" }).click();
    await expect(dose).toHaveValue("60000");
  });

  test("two clients cannot commit with a stale configuration revision", async ({ playwright }) => {
    const baseURL = test.info().project.use.baseURL;
    const clientA = await playwright.request.newContext({ baseURL });
    const clientB = await playwright.request.newContext({ baseURL });
    const saved = { ...zone, id: "1", dose_ul: "60000" };
    const committed = await (await clientA.post("/api/v1/config/owner/zones", {
      data: { expected_revision: "1", zone: saved },
    })).json();
    expect(committed.revision).toBe("2");
    const conflict = await clientB.post("/api/v1/config/owner/zones", {
      data: { expected_revision: "1", zone: saved },
    });
    expect(conflict.status()).toBe(409);
    await clientA.dispose();
    await clientB.dispose();
  });
});
