const { test, expect } = require("@playwright/test");
const fs = require("node:fs/promises");

// Only run with playwright.owner-export.config.js: its commissioned simulator
// uses a fresh temporary persistent profile. Never use these commands on hardware.
test("real owner filtered multipage exports and stale-generation rejection", async ({ page, request }) => {
  const post = async (path, data) => {
    const response = await request.post(path, { data });
    expect(response.ok(), await response.text()).toBe(true);
    return response.json();
  };
  const zone = { id: "0", pc_serial: 2147483649, vc_serial: 1, soil_serial: 1,
    outlet: 0, plant_count: 4, network: 2, policy: 1, basis: 1,
    dose_ul: "50000", volume_limit_ul: "1000000", max_runtime_us: "60000000",
    manual_dose_ul: "50000", manual_basis: 1, manual_max_runtime_us: "60000000",
    recurrence: { kind: 3, weekday_mask: 0, n_days: 1, day_of_month: 0,
      anchor_epoch: String((Math.floor(Date.now() / 86400000) + 366) * 86400),
      hour: 0, minute: 0, window_minutes: 60 } };
  expect((await post("/api/v1/config/owner/zones", { expected_revision: "0", zone })).revision).toBe("1");
  expect((await post("/api/v1/config/owner/zones", { expected_revision: "1",
    zone: { ...zone, vc_serial: 2, soil_serial: 2 } })).revision).toBe("2");
  await post("/api/v1/control/arm", { expected_revision: "2" });
  const ids = [];
  async function admit(i, zoneId) {
    let operation;
    await expect.poll(async () => {
      const response = await request.post("/api/v1/operations/start", { data: { zone_id: zoneId, expected_revision: "2",
        idempotency_key: i.toString(16).repeat(32) } });
      const result = await response.json();
      if (response.status() === 409 && result.error === "suspended") return false;
      expect(response.ok(), JSON.stringify(result)).toBe(true);
      operation = result;
      return true;
    }, { timeout: 5000, intervals: [20] }).toBe(true);
    expect(operation).toMatchObject({ new_admission: true, duplicate: false, requested_ul: "200000",
      reserved_ul: "200000", effective_revision: "2" });
    return operation.id;
  }
  async function cancelQueued(id) {
    await post("/api/v1/operations/stop", { id });
    await expect.poll(async () => (await (await request.get("/api/v1/operations?id=" + id)).json()).phase,
      { timeout: 10000 }).toBe(10);
  }
  for (let i = 1; i <= 6; i++) {
    const id = await admit(i, i === 6 ? "2" : "1");
    ids.push(id);
    if (i > 1) {
      await cancelQueued(id);
    }
  }
  await page.goto("/?history_op_zone_id=1#history");
  const review = page.getByRole("button", { name: "Review operations export scope" });
  await expect(review).toBeEnabled();
  await review.click();
  await expect(page.locator("#owner-history-export-scope")).toBeVisible();
  const extraId = await admit(7, "2");
  await cancelQueued(extraId);
  let downloads = 0;
  page.on("download", () => downloads++);
  const conflict = page.waitForResponse(response => response.url().includes("/operations/history?") &&
    response.url().includes("generation=") && response.status() === 409);
  await page.getByRole("button", { name: "Prepare recent JSON" }).click();
  await conflict;
  await expect(page.locator("#owner-history-export-status")).toContainText("Export conflict");
  await expect(page.getByRole("link", { name: "Download prepared recent-operation snapshot" })).toHaveCount(0);
  expect(downloads).toBe(0);
  await page.getByRole("button", { name: "Refresh retained history" }).click();
  await expect(review).toBeEnabled();
  const pin = await (await request.get("/api/v1/operations/history?offset=0&zone_id=1")).json();
  expect(pin.total_projected).toBe(5);
  expect(pin.next_offset).toBe(4);
  await review.click();
  const scope = page.locator("#owner-history-export-scope");
  await expect(scope).toHaveText("Frozen applied filters: Zone ID (exact decimal)=1; Trigger=Any; Outcome=Any; " +
    "Accepted-time range [start,end)=[unbounded,unbounded). Authority / generation / retained high-water ID: " +
    `${pin.authority} / ${pin.generation} / ${pin.retained_highwater_id}; Matching count: 5. ` +
    "Bounded recent retained projection, not complete history; older records may match. " +
    "Recorded times use per-operation monotonic microseconds, not UTC. " +
    "No accepted-time range is applied; unknown accepted_us is not filtered out by time.");
  let release, arrived;
  const gate = new Promise(resolve => { release = resolve; });
  const waiting = new Promise(resolve => { arrived = resolve; });
  const routePattern = "**/api/v1/operations/history?*";
  const holdContinuation = async route => {
    const query = new URL(route.request().url()).searchParams;
    if (query.get("offset") === "4" && query.get("generation") === pin.generation) {
      arrived();
      await gate;
    }
    await route.continue();
  };
  await page.route(routePattern, holdContinuation);
  const continuationConflict = page.waitForResponse(response => {
    const url = new URL(response.url());
    return url.pathname === "/api/v1/operations/history" && url.searchParams.get("offset") === "4" &&
      url.searchParams.get("generation") === pin.generation && response.status() === 409;
  });
  let lastId;
  try {
    await page.getByRole("button", { name: "Prepare recent JSON" }).click();
    await waiting;
    await expect(page.locator("#owner-history-export-status")).toContainText("4 / 5 records validated");
    await expect(page.getByRole("link", { name: "Download prepared recent-operation snapshot" })).toHaveCount(0);
    lastId = await admit(8, "2");
    await cancelQueued(lastId);
  } finally {
    release();
  }
  await continuationConflict;
  await page.unroute(routePattern, holdContinuation);
  await expect(page.locator("#owner-history-export-status")).toContainText("Export conflict");
  await expect(page.getByRole("link", { name: "Download prepared recent-operation snapshot" })).toHaveCount(0);
  expect(downloads).toBe(0);
  await post("/api/v1/operations/stop", { id: ids[0] });
  await expect.poll(async () => (await (await request.get("/api/v1/operations?id=" + ids[0])).json()).phase,
    { timeout: 10000 }).toBe(10);
  const first = await (await request.get("/api/v1/operations/history?offset=0&zone_id=1")).json();
  expect(first.total_projected).toBe(5);
  expect(first.next_offset).toBe(4);
  const secondResponse = await request.get(`/api/v1/operations/history?offset=4&zone_id=1&generation=${first.generation}`);
  expect(secondResponse.ok()).toBe(true);
  const second = await secondResponse.json();
  expect(second.next_offset).toBeNull();
  const entries = [...first.entries, ...second.entries];
  expect(entries.map(entry => entry.id)).toEqual(ids.slice(0, 5).reverse());
  expect(entries.map(entry => entry.id)).not.toContain(ids[5]);
  expect(entries.map(entry => entry.id)).not.toContain(extraId);
  expect(entries.map(entry => entry.id)).not.toContain(lastId);
  for (const entry of entries) {
    expect(entry).toMatchObject({ zone_id: "1", trigger: 2, phase: 10, rejection: 0,
      effective_revision: "2", requested_ul: "200000", reserved_ul: "200000" });
    if (entry.id !== ids[0]) expect(entry.outcome).toBe(2);
  }
  const unfiltered = await (await request.get("/api/v1/operations/history?offset=0")).json();
  expect(unfiltered.total_projected).toBe(8);
  expect(unfiltered.entries.map(entry => entry.id)).toEqual([lastId, extraId, ids[5], ids[4]]);
  expect(unfiltered.entries.slice(0, 3).map(entry => entry.zone_id)).toEqual(["2", "2", "2"]);

  const requests = [];
  page.on("request", req => { if (req.url().includes("/operations/history?")) requests.push(req.url()); });
  await page.getByRole("button", { name: "Refresh retained history" }).click();
  await expect(review).toBeEnabled();
  const fields = ["id", "zone_id", "trigger", "phase", "outcome", "rejection", "effective_revision", "isolation_quality", "requested_ul", "reserved_ul", "common_meter_ul", "estimated_destination_ul", "uncertain_ul", "accepted_us", "started_us", "finished_us"];
  const expectedEntries = entries.map(entry => Object.fromEntries(fields.map(key => [key, entry[key]])));
  const metadata = { schema: "irr.owner.recent-operations.export.v1", source: "owner", coverage: "recent_owner_projection",
    complete_history: false, authority: first.authority, generation: first.generation,
    retained_highwater_id: first.retained_highwater_id, total_projected: 5,
    filters: JSON.stringify({ zone_id: "1", trigger: null, outcome: null, start: null, end: null }),
    filter_time_basis: "not_applied", accepted_us_unknown_policy: "not_filtered_by_accepted_time",
    exported_count: 5, time_basis: "per_operation_monotonic_us_not_utc", volume_unit: "uL",
    measurement_scope: "common_meter_not_destination_receipt", isolation_scope: "recorded_evidence_not_live_safety_guarantee",
    electrical_evidence_scope: "not_hydraulic_isolation_or_mechanical_closure" };
  for (const format of ["JSON", "CSV"]) {
    await review.click();
    requests.length = 0;
    await page.getByRole("button", { name: "Prepare recent " + format }).click();
    const link = page.getByRole("link", { name: "Download prepared recent-operation snapshot" });
    await expect(link).toBeVisible();
    const pinned = requests.map(url => new URL(url).searchParams).filter(q => q.has("generation"));
    expect(pinned.map(q => q.get("offset"))).toEqual(["0", "4"]);
    expect(pinned.every(q => q.get("generation") === first.generation && q.get("zone_id") === "1")).toBe(true);
    const [download] = await Promise.all([page.waitForEvent("download"), link.click()]);
    const body = await fs.readFile(await download.path(), "utf8");
    if (format === "JSON") {
      const actual = JSON.parse(body);
      expect(JSON.parse(actual.filters)).toEqual(JSON.parse(metadata.filters));
      delete actual.filters;
      const { filters, ...otherMetadata } = metadata;
      expect(actual).toEqual({ ...otherMetadata, entries: expectedEntries });
    }
    else {
      const cell = value => value == null ? "" : '"' + String(value).replace(/"/g, '""') + '"';
      const expected = Object.entries(metadata).map(([key, value]) => ["# " + key, value].map(cell).join(",")).join("\r\n") +
        "\r\n\r\n" + fields.map(cell).join(",") + "\r\n" +
        expectedEntries.map(entry => fields.map(key => cell(entry[key])).join(",") + "\r\n").join("");
      expect(body).toBe(expected);
    }
  }
});
