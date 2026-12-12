const { test, expect } = require("@playwright/test");

/* Commissioned-owner browser fixture (active + queued). Provisioned from the
 * flow-observation profile, then a zone is added, the owner is armed, and four
 * operations are admitted so one is active and three are queued. This is
 * synthetic qualification and does not start any real hydraulic work. */

const zone = { id: "0", pc_serial: 2147483649, vc_serial: 1, soil_serial: 1,
  outlet: 0, plant_count: 4, network: 2, policy: 1, basis: 1,
  dose_ul: "50000", volume_limit_ul: "1000000", max_runtime_us: "60000000",
  manual_dose_ul: "50000", manual_basis: 1, manual_max_runtime_us: "60000000",
  recurrence: { kind: 3, weekday_mask: 0, n_days: 1, day_of_month: 0,
    anchor_epoch: String((Math.floor(Date.now() / 86400000) + 366) * 86400),
    hour: 0, minute: 0, window_minutes: 60 } };

test.describe("commissioned owner (active + queued)", () => {
  test.beforeAll(async ({ request }) => {
    const added = await (await request.post("/api/v1/config/owner/zones", {
      data: { expected_revision: "0", zone },
    })).json();
    expect(added.revision).toBe("1");
    const arm = await request.post("/api/v1/control/arm", { data: { expected_revision: "1" } });
    expect(arm.ok(), await arm.text()).toBe(true);
    for (const key of ["1", "2", "3", "4"]) {
      const admitted = await (await request.post("/api/v1/operations/start", {
        data: { zone_id: "1", expected_revision: "1", idempotency_key: key.repeat(32) },
      })).json();
      expect(typeof admitted.id, JSON.stringify(admitted)).toBe("string");
      expect(admitted.id).toMatch(/^[1-9][0-9]*$/);
    }
  });

  test("queue reports one active and three waiting operations", async ({ request }) => {
    const queue = await (await request.get("/api/v1/operations/queue")).json();
    expect(queue.active).not.toBeNull();
    expect(queue.waiting).toHaveLength(3);
    expect(queue.waiting_count).toBe(3);
    expect(queue.durable_live_count).toBe(4);
  });

  test("watering renders the live delivery queue", async ({ page }) => {
    await page.goto("/#watering");
    await expect(page.getByText("Live Delivery Queue")).toBeAttached();
  });

  test("history renders the retained owner operations", async ({ page }) => {
    await page.goto("/#history");
    await expect(page.getByText("Recent owner operations")).toBeAttached();
  });
});
