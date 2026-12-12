const { test, expect } = require("@playwright/test");

// Mocked, validated buckets exercise browser interactions, not telemetry service behavior.
test("WUI-23 History graph interactions remain view-only", async ({ page }) => {
  const telemetryRequests = [];
  const writes = [];
  let fixtureStart;
  let failSingle = false, failMulti = false;
  page.on("request", request => {
    const url = new URL(request.url());
    if (url.pathname.includes("/telemetry")) telemetryRequests.push(request.url());
    if (!["GET", "HEAD", "OPTIONS"].includes(request.method())) writes.push(request.url());
  });
  await page.route("**/api/v1/telemetry/catalog", route => route.fulfill({ json: {
    schema: 1, ranges: [
      { id: "rolling_300s", kind: "rolling", seconds: 300, supported: true },
      { id: "rolling_3600s", kind: "rolling", seconds: 3600, supported: true },
    ],
  } }));
  await page.route("**/api/v1/history/telemetry?*", async route => {
    if (failSingle) return route.fulfill({ status: 400, json: { error: "range_conflict" } });
    const q = new URL(route.request().url()).searchParams;
    const end = Number(q.get("end"));
    const start = q.has("range") ? end - Number(q.get("range").match(/^rolling_(\d+)s$/)[1]) : Number(q.get("start"));
    fixtureStart = start;
    const width = Number(q.get("bucket"));
    const total = Math.ceil((end - start) / width);
    const buckets = Array.from({ length: Math.min(total, 16) }, (_, i) => ({
      t: start + i * width, count: i === 1 ? 0 : 2, gaps: 0,
      min: i === 1 ? 0 : 10, max: i === 1 ? 0 : 14, mean: i === 1 ? 0 : 12,
    }));
    await route.fulfill({ json: {
      bucket_sec: width,
      range: { start, end, basis: "utc_epoch_s", start_inclusive: true, end_exclusive: true,
        anchor: q.has("range") ? "rolling_end" : "caller_supplied" },
      bucket_bounds: { total, returned: buckets.length, truncated: total > 16 },
      coverage: { source: "hot", retained: 8, capacity: 64, matching: 4, evicted: 0,
        gaps: 1, wrapped: false, ring_exhausted: false, unknown_time: 3, invalid_samples: 0,
        unreadable_slots: 0, empty_slots: 56, complete: false, qualification: "retained_only_not_complete_history" },
      series: { kind: "history_channel", channel: "any", quantity: "unclassified_scalar",
        canonical_unit: null, conversion: "unsupported_no_canonical_unit",
        calibration: "unsupported_no_calibration_revision", interchangeable: false },
      uncertain: 3, buckets,
    } });
  });
  await page.goto("/#history");
  const canvas = page.getByRole("img", { name: "Telemetry chart" });
  const controls = page.getByRole("group", { name: "Chart view controls" });
  const button = name => controls.getByRole("button", { name, exact: true });
  const status = page.locator("#history-view-status");
  const cursor = page.locator("#history-chart-cursor");
  await expect(status).toHaveText("Visible buckets: 1-12 / 12");
  expect(telemetryRequests.filter(url => new URL(url).pathname.endsWith("/history/telemetry"))).toHaveLength(1);
  const initialRequests = [...telemetryRequests];
  const bucketTable = page.getByRole("table", { name: /Aggregated telemetry buckets/ });
  const expectWindow = async (start, end) => {
    await expect(bucketTable.locator("tbody tr")).toHaveCount(end - start);
    await expect(bucketTable.locator("tbody tr td:first-child")).toHaveText(
      Array.from({ length: end - start }, (_, i) => String(fixtureStart + (start + i) * 300)));
  };
  await expect(bucketTable.locator("caption")).toContainText("visible loaded bucket window");
  await expectWindow(0, 12);
  await expect(button("Zoom out")).toBeDisabled();
  await expect(button("Reset")).toBeDisabled();

  await button("Zoom in").click();
  await expect(status).toHaveText("Visible buckets: 4-9 / 12");
  await expectWindow(3, 9);
  await button("Pan right").click();
  await expect(status).toHaveText("Visible buckets: 5-10 / 12");
  await expectWindow(4, 10);
  await button("Pan left").click();
  await expect(status).toHaveText("Visible buckets: 4-9 / 12");
  await button("Zoom out").click();
  await expect(status).toHaveText("Visible buckets: 1-12 / 12");

  await canvas.focus();
  await expect(canvas).toBeFocused();
  await page.keyboard.press("+");
  await expect(status).toHaveText("Visible buckets: 4-9 / 12");
  await page.keyboard.press("ArrowRight");
  await expect(status).toHaveText("Visible buckets: 5-10 / 12");
  await page.keyboard.press("ArrowLeft");
  await expect(status).toHaveText("Visible buckets: 4-9 / 12");
  await page.keyboard.press("-");
  await expect(status).toHaveText("Visible buckets: 1-12 / 12");

  await canvas.scrollIntoViewIfNeeded();
  const box = await canvas.boundingBox();
  const move = async fraction => page.mouse.move(box.x + box.width * fraction, box.y + box.height / 2);
  await move(0.05);
  await expect(cursor).toHaveText(`Bucket time: t=${fixtureStart} · Value: 12`);
  await move(0.13);
  await expect(cursor).toHaveText(`Bucket time: t=${fixtureStart + 300} · Value: Unknown (no samples)`);
  await page.mouse.wheel(0, -100);
  await expect(status).toHaveText("Visible buckets: 4-9 / 12");
  await move(0.8);
  await page.mouse.down();
  await move(0.3);
  await page.mouse.up();
  await expect(status).toHaveText("Visible buckets: 7-12 / 12");
  await expectWindow(6, 12);
  await page.mouse.wheel(0, 100);
  await expect(status).toHaveText("Visible buckets: 1-12 / 12");
  await button("Zoom in").click();
  await button("Reset").click();
  await expect(status).toHaveText("Visible buckets: 1-12 / 12");
  await expect(cursor).toBeHidden();
  await canvas.focus();
  await page.keyboard.press("+");
  await page.keyboard.press("Home");
  await expect(status).toHaveText("Visible buckets: 1-12 / 12");
  const cleanCanvas = await canvas.evaluate(el => el.toDataURL());
  await canvas.hover();
  await expect(cursor).toBeVisible();
  expect(await canvas.evaluate(el => el.toDataURL())).not.toBe(cleanCanvas);
  await page.mouse.move(0, 0);
  await expect(cursor).toBeHidden();
  expect(await canvas.evaluate(el => el.toDataURL())).toBe(cleanCanvas);
  for (const [style, contentWidth, outerWidth] of [
    [{ width: "503.375px", zoom: "1.35", transform: "none", boxSizing: "content-box" }, 503.375, 541.375],
    [{ width: "503.375px", zoom: "1", transform: "scale(0.73, 0.9)", boxSizing: "border-box" }, 465.375, 503.375],
    [{ width: "417.625px", zoom: "1.2", transform: "scale(0.8, 0.9)", boxSizing: "content-box" }, 417.625, 455.625],
  ]) {
    await canvas.evaluate((el, value) => Object.assign(el.style, {
      borderStyle: "solid", borderWidth: "3px 7px 5px 11px", padding: "4px 13px 6px 7px", ...value,
    }), style);
    await canvas.scrollIntoViewIfNeeded();
    let bounds = await canvas.boundingBox();
    const x = fraction => bounds.x + bounds.width * (18 + contentWidth * fraction) / outerWidth;
    let y = bounds.y + bounds.height / 2;
    await page.mouse.move(x((30 + 580 / 11) / 640), y);
    await expect(cursor).toHaveText(`Bucket time: t=${fixtureStart + 300} · Value: Unknown (no samples)`);
    await button("Zoom in").click();
    await canvas.scrollIntoViewIfNeeded();
    bounds = await canvas.boundingBox();
    y = bounds.y + bounds.height / 2;
    await page.mouse.move(x(0.8), y);
    await page.mouse.down();
    await page.mouse.move(x(0.3), y);
    await page.mouse.up();
    await expect(status).toHaveText("Visible buckets: 7-12 / 12");
    await button("Reset").click();
  }
  // A zero-size element cannot receive a physical pointer; exercise fail-closed geometry directly.
  await canvas.evaluate(el => { el.style.width = "0px"; el.style.border = "0"; });
  expect(await page.evaluate(() => historyPointerOffsetX({ clientX: 10 }))).toBeNull();
  await canvas.evaluate(el => { Object.assign(el.style, { width: "503px", height: "0px", boxSizing: "content-box", border: "5px solid", padding: "9px" }); });
  expect(await page.evaluate(() => historyPointerOffsetX({ clientX: 10 }))).toBeNull();
  await canvas.evaluate(el => { el.style.height = "220px"; });
  await page.mouse.move(0, 0);
  await canvas.hover();
  await expect(cursor).toBeVisible();
  // Cancellation is injected because desktop Chromium cannot produce physical touch cancellation.
  await canvas.dispatchEvent("pointerdown", { pointerId: 1, pointerType: "touch", clientX: 100 });
  await canvas.dispatchEvent("pointercancel", { pointerId: 1, pointerType: "touch" });
  await expect(cursor).toBeHidden();
  expect(await canvas.evaluate(el => getComputedStyle(el).touchAction)).toBe("auto");
  await expectWindow(0, 12);
  expect(telemetryRequests).toEqual(initialRequests);
  expect(writes).toEqual([]);
  await canvas.evaluate(el => { el.style.cssText = ""; });

  await page.route("**/api/v1/history/telemetry/series?*", async route => {
    if (failMulti) return route.fulfill({ status: 400, json: { error: "range_conflict" } });
    const q = new URL(route.request().url()).searchParams;
    const end = Number(q.get("end")), start = end - 3600, width = Number(q.get("bucket"));
    const buckets = Array.from({ length: 12 }, (_, i) => ({
      t: start + i * width, count: 2, gaps: 0, min: 10, max: 18, mean: 14, quality: "measured",
    }));
    await route.fulfill({ json: {
      range: { start, end, basis: "utc_epoch_s", start_inclusive: true, end_exclusive: true, anchor: "rolling_end" },
      bucket_sec: width, bucket_bounds: { total: 12, returned: 12, truncated: false },
      complete: false, time_basis: "utc_epoch_s",
      series: q.get("series").split(",").map(pair => {
        const [device, sensor] = pair.split(":");
        return { device, sensor, parameter: "moisture", unit: "percent", buckets,
          coverage: { source: "rolling_sensor_ring", retained: null, capacity: null,
            ring_exhausted: "unknown", complete: false, qualification: "rolling_window_only_not_full_history",
            retention_metadata: "unsupported_sensor_source_exposes_no_counters" } };
      }),
    } });
  });
  await page.getByRole("radio", { name: "Multi series" }).click({ timeout: 5000 });
  await page.getByLabel("Device (canonical decimal)").first().fill("1");
  await page.getByLabel("Sensor (canonical decimal)").first().fill("3");
  await page.getByRole("button", { name: "Add series" }).click();
  await page.getByLabel("Device (canonical decimal)").last().fill("1");
  await page.getByLabel("Sensor (canonical decimal)").last().fill("4");
  await page.getByRole("button", { name: "Load multi-series" }).click();
  await expect(page.locator("#history-series-status")).toContainText("Multi-series telemetry query succeeded");
  const multiRequests = [...telemetryRequests];
  await canvas.evaluate(el => Object.assign(el.style, { width: "417.625px", zoom: "1.2", transform: "scale(0.8, 0.9)" }));
  await canvas.scrollIntoViewIfNeeded();
  const multiPoint = await canvas.evaluate(el => {
    const r = el.getBoundingClientRect(), s = getComputedStyle(el);
    const l = parseFloat(s.borderLeftWidth) + parseFloat(s.paddingLeft);
    const right = parseFloat(s.borderRightWidth) + parseFloat(s.paddingRight);
    const w = parseFloat(s.width), c = s.boxSizing === "border-box" ? w - l - right : w;
    return { x: r.left + r.width * (l + c * (46 + 582 / 11) / 640) / (c + l + right), y: r.top + r.height / 2 };
  });
  await page.mouse.move(multiPoint.x, multiPoint.y);
  await expect(cursor).toContainText("1:3 · moisture (percent): 14");
  await expect(cursor).toContainText("1:4 · moisture (percent): 14");
  await expect(cursor).toContainText(`Bucket time: t=${fixtureStart + 300}`);
  expect(telemetryRequests).toEqual(multiRequests);
  expect(writes).toEqual([]);

  await page.locator("#bucket").fill("50");
  await page.getByRole("radio", { name: "Now", exact: true }).click();
  await expect(page.locator("#history-now-live")).toHaveText("LIVE");
  await expect(page.locator("#history-chart-status")).toContainText("Telemetry query succeeded");
  await expect(page.locator("#history-download-csv")).toBeEnabled();
  const nowRequests = [...telemetryRequests];
  await button("Zoom in").click();
  await expect(page.locator("#history-now-live")).toHaveText("PAUSED");
  await button("Reset").click();
  expect(telemetryRequests).toEqual(nowRequests);
  await page.locator("#bucket").fill("300");
  await page.getByRole("radio", { name: "History", exact: true }).click();
  await expect(page.getByRole("radio", { name: "Multi series" })).toBeChecked();
  await expect(page.locator("#history-chart-status")).toContainText("No History chart is loaded");
  expect(telemetryRequests).toEqual(nowRequests);
  await page.getByRole("button", { name: "Load multi-series" }).click();
  await expect(page.locator("#history-series-status")).toContainText("Multi-series telemetry query succeeded");
  await expect(page.getByLabel("Device (canonical decimal)").first()).toHaveValue("1");

  await button("Zoom in").click();
  failSingle = true;
  await page.getByRole("radio", { name: "Single series" }).click();
  await page.getByRole("button", { name: "Load", exact: true }).click();
  await expect(page.locator("#history-chart-status")).toContainText("No previous valid chart or bucket table");
  await expect(canvas).toBeHidden();
  await expect(button("Reset")).toBeDisabled();
  await expect(page.locator("#history-view-chart-panel table")).toHaveCount(0);

  failSingle = false;
  await page.getByRole("radio", { name: "Multi series" }).click();
  await page.getByRole("radio", { name: "Single series" }).click();
  await page.getByRole("button", { name: "Load", exact: true }).click();
  await expect(canvas).toBeVisible();
  await button("Zoom in").click();
  failMulti = true;
  await page.getByRole("radio", { name: "Multi series" }).click();
  await page.getByRole("button", { name: "Load multi-series" }).click();
  await expect(page.locator("#history-chart-status")).toContainText("No previous valid chart or bucket table");
  await expect(canvas).toBeHidden();
  await expect(button("Reset")).toBeDisabled();
  await expect(page.locator("#history-view-chart-panel table")).toHaveCount(0);
  expect(writes).toEqual([]);

  failMulti = false;
  await page.getByRole("radio", { name: "Single series" }).click();
  await page.locator("#history-range").selectOption("");
  await page.locator("#start").fill("1200");
  await page.locator("#end").fill("2400");
  await page.locator("#bucket").fill("200");
  await page.getByRole("button", { name: "Load", exact: true }).click();
  await expect(page.locator("#history-chart-status")).toContainText("Telemetry query succeeded");
  await page.getByRole("radio", { name: "Table", exact: true }).click();
  const afterTable = [...telemetryRequests];
  await page.getByRole("radio", { name: "History", exact: true }).click();
  await expect(page.locator("#history-chart-status")).toContainText("No History chart is loaded");
  expect(telemetryRequests).toEqual(afterTable);
  await expect(page.locator("#start")).toHaveValue("1200");
  await expect(page.locator("#end")).toHaveValue("2400");
  await expect(page.locator("#bucket")).toHaveValue("200");
  await page.getByRole("button", { name: "Load", exact: true }).click();
  await expect(page.locator("#history-chart-status")).toContainText("Telemetry query succeeded");
  expect(telemetryRequests.at(-1)).toContain("start=1200&end=2400&bucket=200");
  expect(writes).toEqual([]);
});

test("delayed catalog does not overwrite an early custom query", async ({ page }) => {
  let release;
  const gate = new Promise(resolve => { release = resolve; });
  const requests = [];
  page.on("request", request => {
    if (new URL(request.url()).pathname === "/api/v1/history/telemetry") requests.push(request.url());
  });
  await page.route("**/api/v1/telemetry/catalog", async route => {
    await gate;
    await route.fulfill({ json: { schema: 1, ranges: [
      { id: "rolling_3600s", kind: "rolling", seconds: 3600, supported: true },
    ] } });
  });
  await page.route("**/api/v1/history/telemetry?*", async route => {
    const q = new URL(route.request().url()).searchParams;
    const start = Number(q.get("start")), end = Number(q.get("end")), width = Number(q.get("bucket"));
    const buckets = Array.from({ length: Math.ceil((end - start) / width) }, (_, i) => ({
      t: start + i * width, count: 2, gaps: 0, min: 10, max: 14, mean: 12,
    }));
    await route.fulfill({ json: {
      bucket_sec: width,
      range: { start, end, basis: "utc_epoch_s", start_inclusive: true, end_exclusive: true, anchor: "caller_supplied" },
      bucket_bounds: { total: buckets.length, returned: buckets.length, truncated: false },
      coverage: { source: "hot", retained: 8, capacity: 64, matching: 4, evicted: 0, gaps: 1,
        wrapped: false, ring_exhausted: false, unknown_time: 3, invalid_samples: 0, unreadable_slots: 0,
        empty_slots: 56, complete: false, qualification: "retained_only_not_complete_history" },
      series: { kind: "history_channel", channel: "any", quantity: "unclassified_scalar", canonical_unit: null,
        conversion: "unsupported_no_canonical_unit", calibration: "unsupported_no_calibration_revision", interchangeable: false },
      uncertain: 3, buckets,
    } });
  });
  await page.goto("/#history");
  await page.locator("#start").fill("1200");
  await page.locator("#end").fill("2400");
  await page.locator("#bucket").fill("200");
  await page.getByRole("button", { name: "Load", exact: true }).click();
  await expect(page.locator("#history-chart-status")).toContainText("Telemetry query succeeded");
  expect(requests).toHaveLength(1);
  release();
  await expect(page.locator("#history-range option[value=rolling_3600s]")).toHaveCount(1);
  expect(requests).toHaveLength(1);
  await expect(page.locator("#history-view-status")).toHaveText("Visible buckets: 1-6 / 6");
  await expect(page.locator("#history-chart-status")).toContainText("Telemetry query succeeded");
});

test("pre-catalog draft survives a Table round trip without a History query", async ({ page }) => {
  let release;
  const gate = new Promise(resolve => { release = resolve; });
  const requests = [];
  page.on("request", request => {
    if (new URL(request.url()).pathname === "/api/v1/history/telemetry") requests.push(request.url());
  });
  await page.route("**/api/v1/telemetry/catalog", async route => {
    await gate;
    await route.fulfill({ json: { schema: 1, ranges: [
      { id: "rolling_3600s", kind: "rolling", seconds: 3600, supported: true },
    ] } });
  });
  await page.goto("/#history");
  await page.locator("#start").fill("1234");
  await page.locator("#end").fill("2345");
  await page.locator("#bucket").fill("100");
  release();
  await expect(page.locator("#history-range option[value=rolling_3600s]")).toHaveCount(1);
  await page.getByRole("radio", { name: "Table", exact: true }).click();
  await page.getByRole("radio", { name: "History", exact: true }).click();
  await expect(page.locator("#history-chart-status")).toContainText("No History chart is loaded");
  await expect(page.locator("#start")).toHaveValue("1234");
  await expect(page.locator("#end")).toHaveValue("2345");
  await expect(page.locator("#bucket")).toHaveValue("100");
  expect(requests).toEqual([]);
});
