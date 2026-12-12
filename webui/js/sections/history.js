/* History section: telemetry chart, log paging, CSV/JSON export. */

let historyChannel = "any";
let historyCursor = null;
let historyLogs = [];
let historyCanvas = null;
let historyChartStatus = null, historyBucketEl = null, historyTelemetryMetaEl = null;
let historyRangeEl = null, historyRangeNoteEl = null;
let historyTelemetryValid = false;
let historyRangeSeconds = Object.create(null);
let historyCalendarRanges = new Set();
let historyChartGeneration = 0, historyChartController = null;
let historyLogEl = null;
let historyOwnerFilterState = null;
let historyUsageEl = null;
let historyJournalEl = null;
let historyLoadGeneration = 0;
let historyInteractionGeneration = 0, historyInteractionRoot = null, historyInteractionHandler = null;
let stopHistory = () => {};
let historyUsageGeneration = 0, historyUsageController = null;
let historyCanonicalUsageEl = null, historyCanonicalUsageStatusEl = null, historyCanonicalUsageErrorEl = null;
let historyCanonicalUsageValid = false;
let historyCanonicalUsageGeneration = 0, historyCanonicalUsageController = null;

const HISTORY_VIEW_MODES = ["history", "now", "table"];
const HISTORY_NOW_RANGE = "rolling_300s";
const HISTORY_NOW_REFRESH_MS = 5000;
const HISTORY_SCALES = [
  { key: "year", token: null, calendar: "calendar_year", label: "history_scale_year" },
  { key: "month", token: null, calendar: "calendar_month", label: "history_scale_month" },
  { key: "week", token: "rolling_604800s", calendar: "calendar_week", label: "history_scale_week" },
  { key: "day", token: "rolling_86400s", calendar: "calendar_day", label: "history_scale_day" },
  { key: "hour", token: "rolling_3600s", calendar: null, label: "history_scale_hour" },
];
let historyViewMode = "history";
let historyScaleToken = "rolling_86400s";
let historyCommittedScale = null;
let historyCommittedHidden = true, historyCommittedStatus = "";
let historyNowPaused = false;
let historyNowCycle = 0;
let historyNowTimer = null;
let historyCurrentGeneration = 0, historyCurrentController = null;
let historyCurrentValid = false;
let historyModeGroupEl = null, historyModeButtons = Object.create(null);
let historyScaleGroupEl = null, historyScaleButtons = Object.create(null), historyScaleNoteEl = null;
let historyChartPanelEl = null, historyChartFormEl = null;
let historyRangeFieldEl = null, historyStartFieldEl = null, historyEndFieldEl = null;
let historyChartFields = null;
let historyNowBarEl = null, historyNowLiveEl = null, historyNowWindowEl = null;
let historyNowResumeEl = null, historyNowNoteEl = null;
let historyTablePanelEl = null, historyTableBodyEl = null, historyTableStatusEl = null;
let historyTableReceiptEl = null;
let historyVisibilityHandler = null;
let historyTelemetryQuery = null;
let historyDownloadController = null, historyDownloadUrl = null, historyDownloadGeneration = 0;
let historyDownloadPanelEl = null, historyDownloadCsvEl = null, historyDownloadJsonEl = null;
let historyDownloadStatusEl = null, historyDownloadLinkEl = null;
let historyViewState = null, historyViewControlsEl = null;
let historyZoomInEl = null, historyZoomOutEl = null;
let historyPanLeftEl = null, historyPanRightEl = null, historyResetEl = null;
let historyViewStatusEl = null, historyCursorEl = null;
let historyCursorSlot = null, historyDrag = null;
let historyPointers = new Map(), historyPinchDistance = null;
let historySuppressedPointers = new Set();

const HISTORY_TELEMETRY_MAX_PAGES = 256;
const HISTORY_SERIES_MAX = 4;
const HISTORY_SERIES_PAGE_CAPACITY = 16;
const HISTORY_SERIES_MODES = ["single", "multi"];
let historySeriesMode = "single";
let historyHistorySeriesMode = "single";
let historySeriesPairs = [{ device: "", sensor: "" }];
let historySeriesModeGroupEl = null, historySeriesModeButtons = Object.create(null);
let historySeriesFieldsEl = null, historySeriesRowsEl = null;
let historySeriesLoadEl = null, historySeriesMoreEl = null, historySeriesStatusEl = null;
let historySeriesAddEl = null;
let historySeriesState = null;
let historyMultiValid = false;

function stopHistoryNowTimer() {
  if (historyNowTimer !== null) {
    clearTimeout(historyNowTimer);
    historyNowTimer = null;
  }
}

function cancelHistoryCurrent() {
  ++historyCurrentGeneration;
  if (historyCurrentController) historyCurrentController.abort();
  historyCurrentController = null;
}

function cancelHistoryUsage() {
  ++historyUsageGeneration;
  if (historyUsageController) historyUsageController.abort();
  historyUsageController = null;
}

function cancelHistoryCanonicalUsage() {
  ++historyCanonicalUsageGeneration;
  if (historyCanonicalUsageController) historyCanonicalUsageController.abort();
  historyCanonicalUsageController = null;
}

function cancelHistoryChart() {
  ++historyChartGeneration;
  if (historyChartController) historyChartController.abort();
  historyChartController = null;
}

function cancelHistoryDownload() {
  ++historyDownloadGeneration;
  if (historyDownloadController) historyDownloadController.abort();
  historyDownloadController = null;
}

function revokeHistoryDownloadUrl() {
  if (historyDownloadUrl) {
    URL.revokeObjectURL(historyDownloadUrl);
    historyDownloadUrl = null;
  }
  if (historyDownloadLinkEl) {
    historyDownloadLinkEl.hidden = true;
    historyDownloadLinkEl.href = "";
    historyDownloadLinkEl.download = "";
  }
}

function discardHistoryDownload() {
  cancelHistoryDownload();
  revokeHistoryDownloadUrl();
}

function historyTelemetryPageCount(query) {
  if (!query || !telemetryUint(query.bucketTotal) || !telemetryUint(query.pageCapacity) ||
      query.pageCapacity <= 0) return null;
  return Math.max(1, Math.ceil(query.bucketTotal / query.pageCapacity));
}

function historyDownloadAvailable() {
  if (typeof document !== "undefined" && document.hidden === true) return false;
  if (historyViewMode === "table") return false;
  if (historySeriesMode === "multi") return false;
  if (historyTelemetryValid !== true || historyTelemetryQuery === null ||
      historyTelemetryQuery.mode !== historyViewMode) return false;
  const pages = historyTelemetryPageCount(historyTelemetryQuery);
  return pages !== null && pages <= HISTORY_TELEMETRY_MAX_PAGES;
}

function setHistoryDownloadStatus(text) {
  if (historyDownloadStatusEl) historyDownloadStatusEl.textContent = text;
}

function updateHistoryDownloadControls() {
  const table = historyViewMode === "table";
  const multi = historySeriesMode === "multi";
  if (historyDownloadPanelEl) historyDownloadPanelEl.hidden = table;
  const enabled = !multi && historyDownloadAvailable() && historyDownloadController === null;
  if (historyDownloadCsvEl) historyDownloadCsvEl.disabled = !enabled;
  if (historyDownloadJsonEl) historyDownloadJsonEl.disabled = !enabled;
  if (multi && historyDownloadStatusEl)
    setHistoryDownloadStatus(t("history_download_multi_unavailable"));
}

/* View-only pan/zoom/cursor layer. It reads the last validated buckets and
 * never re-queries, mutates evidence or changes the committed query. */

function historyViewSlotTimes(kind, buckets, series) {
  if (kind === "single")
    return (Array.isArray(buckets) ? buckets : []).map(b =>
      b && Number.isSafeInteger(b.t) ? b.t : null);
  const lanes = Array.isArray(series) ? series : [];
  const count = lanes.reduce((max, entry) =>
    Math.max(max, Array.isArray(entry && entry.buckets) ? entry.buckets.length : 0), 0);
  const times = [];
  for (let i = 0; i < count; i++) {
    let value = null;
    for (const entry of lanes) {
      const b = Array.isArray(entry && entry.buckets) ? entry.buckets[i] : null;
      if (b && Number.isSafeInteger(b.t)) { value = b.t; break; }
    }
    times.push(value);
  }
  return times;
}

function historyClearCursor(redraw = false) {
  const hadCursor = historyCursorSlot !== null;
  historyCursorSlot = null;
  if (historyCursorEl) {
    historyCursorEl.hidden = true;
    historyCursorEl.textContent = "";
  }
  if (redraw && hadCursor) historyRenderView();
}

function historyCancelGesture() {
  for (const id of historyPointers.keys()) historySuppressedPointers.add(id);
  historyPointers.clear();
  historyDrag = null;
  historyPinchDistance = null;
}

function historyRenderView() {
  const state = historyViewState;
  if (!state || !historyCanvas) return;
  const options = { startIndex: state.start, endIndex: state.end };
  if (Number.isInteger(historyCursorSlot) &&
      historyCursorSlot >= state.start && historyCursorSlot <= state.end)
    options.cursorIndex = historyCursorSlot;
  if (state.kind === "multi")
    renderSeriesChart(historyCanvas, state.series, state.bucketSec, options);
  else
    renderChart(historyCanvas, state.buckets, state.bucketSec, options);
}

function historySetView(kind, buckets, bucketSec, series) {
  historyCancelGesture();
  const times = historyViewSlotTimes(kind, buckets, series);
  historyViewState = times.length === 0 ? null : {
    kind: kind === "multi" ? "multi" : "single",
    buckets: kind === "multi" ? null : buckets,
    series: kind === "multi" ? series : null,
    bucketSec, times, start: 0, end: times.length - 1,
  };
  historyClearCursor();
  historyRenderView();
  updateHistoryViewControls();
}

function historyClearView() {
  historyViewState = null;
  historyCancelGesture();
  historyClearCursor();
  updateHistoryViewControls();
}

function historyClearSelection() {
  historyClearView();
  historyTelemetryValid = false;
  historyTelemetryQuery = null;
  historyMultiValid = false;
  historySeriesState = null;
  historyCommittedHidden = true;
  historyCommittedStatus = "";
  historyCommittedScale = null;
  updateHistoryScaleControls();
  if (historyCanvas) historyCanvas.hidden = true;
  if (historyBucketEl) { historyBucketEl.innerHTML = ""; historyBucketEl.textContent = ""; }
  if (historyTelemetryMetaEl) { historyTelemetryMetaEl.innerHTML = ""; historyTelemetryMetaEl.textContent = ""; }
  if (historyChartStatus) historyChartStatus.textContent = "";
  if (historySeriesStatusEl) historySeriesStatusEl.textContent = "";
}

function updateHistoryViewControls() {
  const state = historyViewState;
  const count = state ? state.times.length : 0;
  const span = state ? state.end - state.start + 1 : 0;
  if (historyZoomInEl) historyZoomInEl.disabled = !state || span <= 1;
  if (historyZoomOutEl) historyZoomOutEl.disabled = !state || span >= count;
  if (historyPanLeftEl) historyPanLeftEl.disabled = !state || span >= count;
  if (historyPanRightEl) historyPanRightEl.disabled = !state || span >= count;
  if (historyResetEl) historyResetEl.disabled = !state || (state.start === 0 && state.end === count - 1);
  if (historyViewStatusEl) historyViewStatusEl.textContent = state ?
    t("history_view_window") + ": " + (state.start + 1) + "-" + (state.end + 1) + " / " + count :
    t("history_view_window_empty");
}

function historyRenderVisibleBuckets() {
  const state = historyViewState;
  if (!state || state.kind !== "single" || !historyBucketEl) return;
  historyBucketEl.innerHTML = "";
  renderHistoryBuckets(historyBucketEl, {
    buckets: state.buckets.slice(state.start, state.end + 1), bucket_sec: state.bucketSec,
  });
}

function historyZoomView(factor) {
  const state = historyViewState;
  if (!state) return false;
  const count = state.times.length, span = state.end - state.start + 1;
  const next = factor < 1 ? Math.max(1, Math.ceil(span / 2)) :
    Math.min(count, Math.max(span + 1, Math.round(span * 2)));
  if (next === span || count === 0) return false;
  const center = (state.start + state.end) / 2;
  const start = Math.max(0, Math.min(count - next, Math.round(center - (next - 1) / 2)));
  state.start = start;
  state.end = start + next - 1;
  historyClearCursor();
  historyRenderView();
  historyRenderVisibleBuckets();
  updateHistoryViewControls();
  return true;
}

function historyPanView(direction) {
  const state = historyViewState;
  if (!state) return false;
  const count = state.times.length, span = state.end - state.start + 1;
  if (span >= count) return false;
  const step = Math.max(1, Math.floor(span / 4));
  const start = Math.max(0, Math.min(count - span, state.start + direction * step));
  if (start === state.start) return false;
  state.start = start;
  state.end = start + span - 1;
  historyClearCursor();
  historyRenderView();
  historyRenderVisibleBuckets();
  updateHistoryViewControls();
  return true;
}

function historyResetView() {
  const state = historyViewState;
  if (!state) return false;
  const changed = state.start !== 0 || state.end !== state.times.length - 1;
  state.start = 0;
  state.end = state.times.length - 1;
  historyClearCursor();
  historyRenderView();
  historyRenderVisibleBuckets();
  updateHistoryViewControls();
  return changed;
}

function historyPointerOffsetX(ev) {
  if (!ev || !Number.isFinite(ev.clientX) || !historyCanvas) return null;
  const rect = historyCanvas.getBoundingClientRect();
  const style = getComputedStyle(historyCanvas);
  const px = name => parseFloat(style[name]) || 0;
  const left = px("borderLeftWidth") + px("paddingLeft");
  const right = px("borderRightWidth") + px("paddingRight");
  const width = parseFloat(style.width);
  const content = style.boxSizing === "border-box" ? width - left - right : width;
  const outer = content + left + right;
  const height = parseFloat(style.height);
  const vertical = px("borderTopWidth") + px("borderBottomWidth") + px("paddingTop") + px("paddingBottom");
  const contentHeight = style.boxSizing === "border-box" ? height - vertical : height;
  if (!(rect.width > 0 && rect.height > 0 && content > 0 && contentHeight > 0 && outer > 0 && historyCanvas.width > 0)) return null;
  return ((ev.clientX - rect.left) / rect.width * outer - left) / content * historyCanvas.width;
}

function historyViewSlotAt(offsetX) {
  const state = historyViewState;
  if (!state) return null;
  const box = chartPlotBox(state.kind);
  const inner = box.width - box.left - box.right;
  if (!Number.isFinite(offsetX) || inner <= 0) return null;
  const clamped = Math.max(box.left, Math.min(box.left + inner, offsetX));
  const ratio = (clamped - box.left) / inner;
  const first = state.times[state.start], last = state.times[state.end];
  if (Number.isSafeInteger(first) && Number.isSafeInteger(last) && last > first) {
    const target = first + ratio * (last - first);
    let best = state.start, bestDelta = Infinity;
    for (let i = state.start; i <= state.end; i++) {
      const value = state.times[i];
      if (!Number.isSafeInteger(value)) continue;
      const delta = Math.abs(value - target);
      if (delta < bestDelta) { best = i; bestDelta = delta; }
    }
    return best;
  }
  return state.start + Math.round(ratio * (state.end - state.start));
}

function historyCursorBucketValue(bucket) {
  return bucket && bucket.count > 0 && Number.isFinite(bucket.mean) ? bucket.mean : null;
}

function historyCursorValueText(value) {
  return value === null || value === undefined ? t("history_telemetry_no_sample") : String(value);
}

function historyUpdateCursorReadout() {
  if (!historyCursorEl) return;
  const state = historyViewState;
  if (!state || !Number.isInteger(historyCursorSlot)) {
    historyCursorEl.hidden = true;
    historyCursorEl.textContent = "";
    return;
  }
  const slot = historyCursorSlot;
  const time = state.times[slot];
  const parts = [t("history_cursor_time") + ": " +
    (Number.isSafeInteger(time) ? "t=" + time : t("history_telemetry_no_sample"))];
  if (state.kind === "multi") {
    for (const entry of state.series) {
      const bucket = Array.isArray(entry && entry.buckets) ? entry.buckets[slot] : null;
      parts.push(chartSeriesLabel(entry) + ": " +
        historyCursorValueText(historyCursorBucketValue(bucket)));
    }
  } else {
    const bucket = Array.isArray(state.buckets) ? state.buckets[slot] : null;
    parts.push(t("history_cursor_value") + ": " +
      historyCursorValueText(historyCursorBucketValue(bucket)));
  }
  historyCursorEl.textContent = parts.join(" \u00b7 ");
  historyCursorEl.hidden = false;
}

function historyPointerMove(ev) {
  const state = historyViewState;
  if (!state || !historyCanvas || historyCanvas.hidden) return;
  if (Number.isInteger(ev.pointerId) && historySuppressedPointers.has(ev.pointerId)) {
    if (ev.buttons === 0) historySuppressedPointers.delete(ev.pointerId);
    return;
  }
  if (Number.isInteger(ev.pointerId) && !historyPointers.has(ev.pointerId) &&
      (historyDrag || ev.buttons > 0)) return;
  const offsetX = historyPointerOffsetX(ev);
  if (offsetX === null) {
    historyCancelGesture();
    historyClearCursor(true);
    return;
  }
  if (ev && Number.isInteger(ev.pointerId) && historyPointers.has(ev.pointerId)) {
    historyPointers.set(ev.pointerId, offsetX);
    if (historyPointers.size >= 2) {
      const distance = historyPointerDistance();
      if (distance !== null && historyPinchDistance !== null &&
          Math.abs(distance - historyPinchDistance) >= 8) {
        historyZoomView(distance < historyPinchDistance ? 2 : 0.5);
        historyPinchDistance = distance;
      }
      return;
    }
  }
  if (historyDrag) {
    const box = chartPlotBox(state.kind);
    const inner = box.width - box.left - box.right;
    const span = historyDrag.end - historyDrag.start + 1;
    const count = state.times.length;
    if (inner > 0 && span < count) {
      const slots = Math.round((historyDrag.x - offsetX) / inner * span);
      const start = Math.max(0, Math.min(count - span, historyDrag.start + slots));
      if (start !== state.start) {
        state.start = start;
        state.end = start + span - 1;
        historyClearCursor();
        historyRenderView();
        historyRenderVisibleBuckets();
        updateHistoryViewControls();
      }
    }
    return;
  }
  const slot = historyViewSlotAt(offsetX);
  if (slot === null) { historyClearCursor(true); return; }
  historyCursorSlot = slot;
  historyRenderView();
  historyUpdateCursorReadout();
}

function historyPointerDistance() {
  const values = Array.from(historyPointers.values());
  return values.length === 2 ? Math.abs(values[0] - values[1]) : null;
}

function historyPointerDown(ev) {
  pauseHistoryNow();
  if (Number.isInteger(ev.pointerId)) historySuppressedPointers.delete(ev.pointerId);
  const state = historyViewState;
  if (!state) return;
  const offsetX = historyPointerOffsetX(ev);
  if (offsetX === null) {
    historyCancelGesture();
    historyClearCursor(true);
    return;
  }
  if (Number.isInteger(ev.pointerId)) {
    historyPointers.set(ev.pointerId, offsetX);
    if (historyPointers.size >= 2) {
      historyDrag = null;
      historyPinchDistance = historyPointerDistance();
      return;
    }
  }
  historyDrag = { x: offsetX, start: state.start, end: state.end };
}

function historyPointerUp(ev) {
  if (ev && Number.isInteger(ev.pointerId)) {
    if (historySuppressedPointers.delete(ev.pointerId)) return;
    if (!historyPointers.has(ev.pointerId)) return;
    if (historyPointers.size > 1) {
      historyCancelGesture();
      historySuppressedPointers.delete(ev.pointerId);
      historyClearCursor(true);
      return;
    }
    historyPointers.delete(ev.pointerId);
    if (historyPointers.size < 2) historyPinchDistance = null;
  }
  historyDrag = null;
}

function historyChartKeyDown(ev) {
  if (!ev) return;
  const key = ev.key;
  let handled = true;
  if (key === "+" || key === "=" || key === "Add") historyZoomView(0.5);
  else if (key === "-" || key === "_" || key === "Subtract") historyZoomView(2);
  else if (key === "ArrowLeft") historyPanView(-1);
  else if (key === "ArrowRight") historyPanView(1);
  else if (key === "0" || key === "Home") historyResetView();
  else handled = false;
  if (handled && typeof ev.preventDefault === "function") ev.preventDefault();
}

function historyWheelView(ev) {
  if (!ev || !historyViewState) return;
  if (typeof ev.preventDefault === "function") ev.preventDefault();
  const delta = Number.isFinite(ev.deltaY) ? ev.deltaY : 0;
  if (delta === 0) return;
  historyZoomView(delta < 0 ? 0.5 : 2);
}

function leaveHistory() {
  ++historyLoadGeneration;
  ++historyNowCycle;
  stopHistoryNowTimer();
  cancelHistoryCurrent();
  cancelHistoryChart();
  cancelHistoryUsage();
  cancelHistoryCanonicalUsage();
  discardHistoryDownload();
  historySeriesState = null;
  historyMultiValid = false;
  historyClearView();
  historySuppressedPointers.clear();
  historyCanvas = null;
  historyRangeSeconds = Object.create(null);
  historyCalendarRanges = new Set();
  if (historyInteractionRoot && historyInteractionHandler && historyInteractionRoot.removeEventListener)
    for (const name of ["click", "input", "change", "submit", "keydown", "pointerdown"])
      historyInteractionRoot.removeEventListener(name, historyInteractionHandler, true);
  historyInteractionRoot = historyInteractionHandler = null;
  stopHistory();
  stopHistory = () => {};
  historyOwnerFilterState = null;
}

async function loadHistory() {
  const generation = ++historyLoadGeneration;
  cancelHistoryChart();
  cancelHistoryUsage();
  cancelHistoryCanonicalUsage();
  stopHistory();
  stopHistory = () => {};
  const root = document.getElementById("history-content");
  root.innerHTML = "";
  try {
    const owner = await ownerHistoryRequest("/config/owner");
    if (generation !== historyLoadGeneration) return;
    if (owner.available === true) {
      await renderOwnerHistory(root, generation);
      return;
    }
    if (owner.available !== false) throw new Error(t("history_error_owner_availability"));
  } catch (e) {
    if (generation === historyLoadGeneration) {
      const notice = document.createElement("p");
      notice.setAttribute("role", "status");
      notice.textContent = t("history_operations_unavailable");
      root.appendChild(notice);
      root.appendChild(errorText(e));
    }
    return;
  }
  historyViewMode = "history";
  historyNowPaused = false;
  historyCurrentValid = false;
  renderHistoryShell(root);
  const chartGeneration = historyChartGeneration, currentGeneration = historyCurrentGeneration;
  const interactionGeneration = historyInteractionGeneration;
  const notice = document.createElement("p");
  notice.setAttribute("role", "status");
  notice.textContent = t("history_operations_unavailable");
  root.appendChild(notice);
  await loadTelemetryCatalog();
  if (generation !== historyLoadGeneration) return;
  if (chartGeneration === historyChartGeneration && currentGeneration === historyCurrentGeneration &&
      interactionGeneration === historyInteractionGeneration && historyViewMode === "history")
    await applyHistoryScale(historyScaleToken);
  if (generation !== historyLoadGeneration) return;
  await loadUsage();
  await loadCanonicalUsage();
  await loadJournal();
    await loadHistoryLogs(null);
}

async function ownerHistoryRequest(path, signal) {
  const controller = new AbortController();
  const abort = () => controller.abort();
  if (signal) {
    if (signal.aborted) abort();
    else signal.addEventListener("abort", abort, { once: true });
  }
  const timer = setTimeout(() => controller.abort(), 5000);
  try { return await apiResult(await fetch(API + path, { signal: controller.signal })); }
  finally { clearTimeout(timer); if (signal) signal.removeEventListener("abort", abort); }
}

function historyUint(value, zero = true) {
  return typeof value === "string" && /^(0|[1-9][0-9]*)$/.test(value) &&
    (zero || value !== "0") && (value.length < 20 ||
      (value.length === 20 && value <= "18446744073709551615"));
}

function historyIdLess(a, b) { return a.length < b.length || (a.length === b.length && a < b); }

const historyEmptyFilters = () => ({ zone_id: null, trigger: null, outcome: null, start: null, end: null });

const HISTORY_FILTER_PREFIX = "history_op_";

function historyValidateFilters(values) {
  const zone = values.zone_id, trigger = values.trigger, outcome = values.outcome;
  if (zone !== "" && !historyUint(zone, false)) throw historyFilterError("history_filters_invalid_zone");
  if (trigger !== "" && !/^[0-5]$/.test(trigger)) throw historyFilterError("history_filters_invalid_trigger");
  if (outcome !== "" && !/^[0-4]$/.test(outcome)) throw historyFilterError("history_filters_invalid_outcome");
  const time = (text, code) => {
    if (text === "") return null;
    if (!historyUint(text) || !historyIdLess(text, "9223372036854775807")) throw historyFilterError(code);
    return text;
  };
  const start = time(values.start, "history_filters_invalid_start");
  const end = time(values.end, "history_filters_invalid_end");
  if (start !== null && end !== null && historyIdLess(end, start)) throw historyFilterError("history_filters_invalid_range");
  return { zone_id: zone || null, trigger: trigger || null, outcome: outcome || null, start, end };
}

function historyUrlFilters() {
  const values = Object.fromEntries(Object.keys(historyEmptyFilters()).map(key => [key, ""]));
  if (typeof window === "undefined") return historyValidateFilters(values);
  const params = new URLSearchParams(window.location.search);
  const seen = new Set();
  for (const [name, value] of params) {
    if (!name.startsWith(HISTORY_FILTER_PREFIX)) continue;
    const key = name.slice(HISTORY_FILTER_PREFIX.length);
    if (!Object.prototype.hasOwnProperty.call(values, key) || seen.has(key) || value === "")
      throw historyFilterError("history_filters_invalid_url");
    seen.add(key); values[key] = value;
  }
  return historyValidateFilters(values);
}

function historyWriteUrl(filters) {
  if (typeof window === "undefined") return;
  const url = new URL(window.location.href);
  for (const key of [...url.searchParams.keys()])
    if (key.startsWith(HISTORY_FILTER_PREFIX)) url.searchParams.delete(key);
  for (const [key, value] of Object.entries(filters))
    if (value !== null) url.searchParams.set(HISTORY_FILTER_PREFIX + key, value);
  if (url.href !== window.location.href) window.history.pushState(null, "", url.href);
}

const historyFormat = (key, values) => t(key).replace(/\{(\w+)\}/g,
  (_, name) => String(values[name] ?? ""));
const historyPhaseKeys = ["history_phase_validating", "history_phase_persisting", "history_phase_queued",
  "history_phase_preparing", "history_phase_opening", "history_phase_starting", "history_phase_delivering",
  "history_phase_stopping", "history_phase_isolating", "history_phase_finalizing", "history_phase_terminal"];
const historyOutcomeKeys = ["history_outcome_pending", "history_outcome_success_recorded",
  "history_outcome_cancelled", "history_outcome_failed", "history_outcome_uncertain"];
const historyTriggerKeys = ["history_trigger_schedule", "history_trigger_moisture", "history_trigger_manual",
  "history_trigger_maintenance", "history_trigger_self_test", "history_trigger_update"];
const historyPhase = value => t(historyPhaseKeys[value] || "status_unknown");
const historyOutcome = value => t(historyOutcomeKeys[value] || "status_unknown");
const historyTrigger = value => t(historyTriggerKeys[value] || "status_unknown");

function historyFiltersActive(filters) {
  return Boolean(filters) && (filters.zone_id !== null || filters.trigger !== null ||
    filters.outcome !== null || filters.start !== null || filters.end !== null);
}

function historyFilterSame(req, got) { return req === null ? got === null : got === req; }

function historyFilterSameNumber(req, got) {
  return req === null ? got === null : Number.isInteger(got) && String(got) === req;
}

function historyFilterError(code) {
  const error = new Error(t(code));
  error.filterCode = code;
  return error;
}

function historyPath(offset, filters, generation) {
  let path = "/operations/history?offset=" + offset;
  if (offset > 0) path += "&generation=" + generation;
  if (filters.zone_id !== null) path += "&zone_id=" + filters.zone_id;
  if (filters.trigger !== null) path += "&trigger=" + filters.trigger;
  if (filters.outcome !== null) path += "&outcome=" + filters.outcome;
  if (filters.start !== null) path += "&start=" + filters.start;
  if (filters.end !== null) path += "&end=" + filters.end;
  return path;
}

function filterOption(value, text) {
  const option = document.createElement("option");
  option.value = value; option.textContent = text;
  return option;
}

function historyRecordValid(entry) {
  return entry && historyUint(entry.id, false) && historyUint(entry.zone_id, false) &&
    Number.isInteger(entry.phase) && entry.phase >= 0 && entry.phase <= 10 &&
    Number.isInteger(entry.outcome) && entry.outcome >= 0 && entry.outcome <= 4 &&
    Number.isInteger(entry.trigger) && entry.trigger >= 0 && entry.trigger <= 5 &&
    Number.isInteger(entry.rejection) && entry.rejection >= 0 && entry.rejection <= 12 &&
    Number.isInteger(entry.isolation_quality) && entry.isolation_quality >= 0 && entry.isolation_quality <= 3 &&
    historyUint(entry.effective_revision) && !historyIdLess("4294967295", entry.effective_revision) &&
    historyUint(entry.requested_ul) && historyUint(entry.reserved_ul) &&
    [entry.common_meter_ul, entry.estimated_destination_ul, entry.uncertain_ul].every(v => v === null || historyUint(v)) &&
    [entry.accepted_us, entry.started_us, entry.finished_us].every(v => v === null ||
      (historyUint(v) && !historyIdLess("9223372036854775806", v)));
}

function historyAuthorityValid(observed) {
  return observed && observed.retained_lookup === true && /^[0-9a-f]{32}$/.test(observed.identity || "") &&
    observed.identity !== "0".repeat(32);
}

function historyRetainedMissing(error) {
  return error.status === 404 && error.body && error.body.error === "not_retained" &&
    typeof error.body.ready === "boolean" && typeof error.body.durable === "boolean";
}

function historyRetainedValid(data, id, authority) {
  return data && data.authority === authority && data.id === id && data.read_only === true && data.permission === false &&
    data.complete_history === false && data.lookup_scope === "retained_journal" &&
    data.time_basis === "per_operation_monotonic_us_not_utc" && typeof data.ready === "boolean" &&
    typeof data.durable === "boolean" && data.duplicate === false && data.new_admission === false && historyRecordValid(data);
}

function renderHistoryRetained(data) {
  const quantity = value => value === null ? t("history_owner_unknown") : value + " uL";
  const list = document.createElement("dl"); list.className = "debug-dl";
  for (const [label, value] of [
    [t("history_store_authority"), data.authority], [t("history_operation_id"), data.id],
    [t("history_zone_id"), data.zone_id], [t("history_effective_revision"), data.effective_revision],
    [t("history_trigger"), historyTrigger(data.trigger)],
    [t("history_recorded_phase_outcome"), historyPhase(data.phase) + " / " + historyOutcome(data.outcome)],
    [t("history_recorded_rejection"), t("history_rejection_" + data.rejection)],
    [t("history_isolation_quality"), t("history_isolation_" + data.isolation_quality)],
    [t("history_requested"), quantity(data.requested_ul)], [t("history_reserved"), quantity(data.reserved_ul)],
    [t("history_common_meter"), quantity(data.common_meter_ul)],
    [t("history_estimated_destination"), quantity(data.estimated_destination_ul)],
    [t("history_uncertain_label"), quantity(data.uncertain_ul)],
    [t("history_accepted_monotonic"), data.accepted_us ?? t("history_owner_unknown")],
    [t("history_started_monotonic"), data.started_us ?? t("history_owner_unknown")],
    [t("history_finished_monotonic"), data.finished_us ?? t("history_owner_unknown")],
    [t("history_admission_ready"), String(data.ready)], [t("history_durable_backing"), String(data.durable)]]) {
    const key = document.createElement("dt"), val = document.createElement("dd");
    key.textContent = label; val.textContent = value; list.appendChild(key); list.appendChild(val);
  }
  return list;
}

async function renderOwnerHistory(root, loadGeneration) {
  const panel = document.createElement("div"); panel.className = "panel";
  const title = document.createElement("h3"); title.textContent = t("history_owner_title"); panel.appendChild(title);
  const coverage = document.createElement("p"); coverage.textContent = t("history_owner_coverage"); panel.appendChild(coverage);
  const isolationNote = document.createElement("p"); isolationNote.textContent = t("history_isolation_note"); panel.appendChild(isolationNote);
  const refresh = document.createElement("button"); refresh.textContent = t("history_owner_refresh"); refresh.type = "button";
  const more = document.createElement("button"); more.textContent = t("history_owner_more"); more.type = "button"; more.disabled = true;
  panel.appendChild(refresh); panel.appendChild(more);
  const review = document.createElement("button"); review.type = "button";
  review.textContent = t("history_export_review"); panel.appendChild(review);
  const reviewPanel = document.createElement("div"); reviewPanel.hidden = true;
  reviewPanel.setAttribute("role", "region"); reviewPanel.setAttribute("aria-label", t("history_export_review")); panel.appendChild(reviewPanel);
  const exportScope = document.createElement("p"); exportScope.id = "owner-history-export-scope"; reviewPanel.appendChild(exportScope);
  const csv = document.createElement("button"), json = document.createElement("button");
  csv.type = json.type = "button";
  csv.textContent = t("history_owner_prepare_csv"); json.textContent = t("history_owner_prepare_json");
  reviewPanel.appendChild(csv); reviewPanel.appendChild(json);
  const download = document.createElement("a"); download.hidden = true;
  download.textContent = t("history_owner_download"); panel.appendChild(download);
  const exportStatus = document.createElement("p"); exportStatus.id = "owner-history-export-status";
  exportStatus.setAttribute("role", "status"); exportStatus.setAttribute("aria-live", "polite");
  exportStatus.setAttribute("tabindex", "-1"); panel.appendChild(exportStatus);
  const filterForm = document.createElement("form"); filterForm.className = "inline-form";
  const zoneInput = document.createElement("input");
  zoneInput.type = "text"; zoneInput.id = "owner-history-filter-zone"; zoneInput.inputMode = "numeric"; zoneInput.maxLength = 20;
  const triggerSelect = document.createElement("select"); triggerSelect.id = "owner-history-filter-trigger";
  triggerSelect.appendChild(filterOption("", t("history_filters_any")));
  for (let value = 0; value <= 5; ++value) triggerSelect.appendChild(filterOption(String(value), historyTrigger(value)));
  const outcomeSelect = document.createElement("select"); outcomeSelect.id = "owner-history-filter-outcome";
  outcomeSelect.appendChild(filterOption("", t("history_filters_any")));
  for (let value = 0; value <= 4; ++value) outcomeSelect.appendChild(filterOption(String(value), historyOutcome(value)));
  const startInput = document.createElement("input");
  startInput.type = "text"; startInput.id = "owner-history-filter-start"; startInput.inputMode = "numeric"; startInput.maxLength = 20;
  const endInput = document.createElement("input");
  endInput.type = "text"; endInput.id = "owner-history-filter-end"; endInput.inputMode = "numeric"; endInput.maxLength = 20;
  const filterApply = document.createElement("button"); filterApply.type = "submit";
  filterApply.textContent = t("history_filters_apply");
  for (const [labelText, input] of [[t("history_filters_zone"), zoneInput],
    [t("history_filters_trigger"), triggerSelect], [t("history_filters_outcome"), outcomeSelect],
    [t("history_filters_start"), startInput], [t("history_filters_end"), endInput]]) {
    const label = document.createElement("label"); label.className = "field";
    const caption = document.createElement("span"); caption.textContent = labelText;
    label.appendChild(caption); label.appendChild(input); filterForm.appendChild(label);
  }
  filterForm.appendChild(filterApply); panel.appendChild(filterForm);
  const filterNotice = document.createElement("p"); filterNotice.setAttribute("role", "status");
  filterNotice.textContent = t("history_filters_none"); panel.appendChild(filterNotice);
  const filterError = document.createElement("p"); filterError.setAttribute("role", "alert"); panel.appendChild(filterError);
  const notice = document.createElement("p"); notice.setAttribute("role", "status"); panel.appendChild(notice);
  const tableRoot = document.createElement("div"); tableRoot.className = "scroll"; panel.appendChild(tableRoot);
  const accounting = document.createElement("p"); accounting.textContent = t("history_owner_measurement"); panel.appendChild(accounting);
  const budgetTitle = document.createElement("h3"); budgetTitle.textContent = t("history_owner_budget"); panel.appendChild(budgetTitle);
  const budgetNote = document.createElement("p"); budgetNote.textContent = t("history_owner_budget_note"); panel.appendChild(budgetNote);
  const budgetRoot = document.createElement("div"); panel.appendChild(budgetRoot);
  root.appendChild(panel);
  const lookupPanel = document.createElement("div"); lookupPanel.className = "panel";
  const lookupTitle = document.createElement("h3"); lookupTitle.textContent = t("history_lookup_title"); lookupPanel.appendChild(lookupTitle);
  const lookupNote = document.createElement("p"); lookupNote.textContent = t("history_lookup_note"); lookupPanel.appendChild(lookupNote);
  const lookupForm = document.createElement("form"); lookupForm.className = "inline-form";
  const lookupLabel = document.createElement("label"); lookupLabel.textContent = t("history_lookup_id");
  const lookupInput = document.createElement("input"); lookupInput.type = "text"; lookupInput.id = "owner-history-lookup-id";
  lookupInput.inputMode = "numeric"; lookupInput.maxLength = 20; lookupLabel.appendChild(lookupInput);
  const lookupButton = document.createElement("button"); lookupButton.type = "submit";
  lookupButton.textContent = t("history_lookup_read");
  lookupForm.appendChild(lookupLabel); lookupForm.appendChild(lookupButton); lookupPanel.appendChild(lookupForm);
  const lookupNotice = document.createElement("p"); lookupNotice.setAttribute("role", "status"); lookupPanel.appendChild(lookupNotice);
  const lookupResult = document.createElement("div"); lookupResult.id = "owner-history-lookup-result";
  lookupPanel.appendChild(lookupResult); root.appendChild(lookupPanel);
  appendCanonicalUsagePanel(root);
  let sequence = 0, rows = [], generation = null, authority = null, total = 0, next = null, highwater = null;
  let projectedTotal = 0, appliedFilters = historyEmptyFilters();
  if (historyOwnerFilterState) {
    const { draft, applied } = historyOwnerFilterState;
    zoneInput.value = draft.zone_id; triggerSelect.value = draft.trigger; outcomeSelect.value = draft.outcome;
    startInput.value = draft.start; endInput.value = draft.end;
    appliedFilters = { ...applied };
  }
  let exportController = null, exportUrl = null, exportReview = null;
  let pendingPage = null;
  let budgetController = null, budgetSequence = 0;
  let lookupSequence = 0, lookupController = null;
  let sequenceUrl = typeof window === "undefined" ? null : window.location.href;
  const startSequence = () => {
    if (pendingPage) pendingPage.abort();
    pendingPage = null;
    sequenceUrl = typeof window === "undefined" ? null : window.location.href;
    return ++sequence;
  };
  function scopeMatchesUrl() {
    if (typeof window === "undefined") return true;
    if (window.location.hash !== "#history") return false;
    try { return JSON.stringify(historyUrlFilters()) === JSON.stringify(appliedFilters); }
    catch (e) { return false; }
  }
  function updateOperationControls() {
    const matched = scopeMatchesUrl();
    let validUrl = true;
    if (typeof window !== "undefined") {
      try { validUrl = window.location.hash === "#history" && Boolean(historyUrlFilters()); }
      catch (e) { validUrl = false; }
    }
    refresh.disabled = !validUrl || pendingPage !== null;
    more.disabled = pendingPage !== null || !matched || next === null;
    review.disabled = csv.disabled = json.disabled = pendingPage !== null || !matched || generation === null;
  }
  function clearLookup() {
    ++lookupSequence;
    if (lookupController) lookupController.abort();
    lookupController = null;
    lookupResult.innerHTML = ""; lookupResult.textContent = ""; lookupNotice.textContent = "";
    lookupButton.disabled = false;
  }
  function cancelBudget(showUnavailable = true) {
    ++budgetSequence;
    if (budgetController) {
      budgetController.abort(); budgetController = null;
      if (showUnavailable) budgetRoot.textContent = t("history_owner_unavailable");
    }
  }
  function discardExport() {
    if (exportController) exportController.abort();
    exportController = null;
    if (exportUrl) URL.revokeObjectURL(exportUrl);
    exportUrl = null; download.hidden = true; download.removeAttribute("href");
    exportReview = null; reviewPanel.hidden = true;
    exportScope.textContent = ""; exportStatus.textContent = "";
  }
  function onVisibilityChange() {
    if (!document.hidden) return;
    const hadExport = exportController !== null || exportUrl !== null || exportReview !== null;
    discardExport();
    if (hadExport) {
      updateOperationControls();
      exportStatus.textContent = t("history_export_cancelled");
    }
  }
  document.addEventListener("visibilitychange", onVisibilityChange);
  stopHistory = () => {
    historyOwnerFilterState = { draft: { zone_id: zoneInput.value, trigger: triggerSelect.value,
      outcome: outcomeSelect.value, start: startInput.value, end: endInput.value }, applied: { ...appliedFilters } };
    document.removeEventListener("visibilitychange", onVisibilityChange);
    if (typeof window !== "undefined") window.removeEventListener("popstate", onHistoryPopState);
    ++sequence; if (pendingPage) pendingPage.abort(); pendingPage = null;
    cancelBudget(false); discardExport(); clearLookup(); cancelHistoryCanonicalUsage();
  };
  const current = token => loadGeneration === historyLoadGeneration && token === sequence &&
    (typeof window === "undefined" || (window.location.hash === "#history" && window.location.href === sequenceUrl));
  const quantity = value => value === null ? t("history_owner_unknown") : value + " uL";
  function renderRows() {
    tableRoot.innerHTML = "";
    const table = document.createElement("table"), head = document.createElement("thead"), header = document.createElement("tr");
    for (const label of [t("history_operation_id"), t("history_zone_id"), t("history_trigger"),
      t("history_recorded_phase_outcome"), t("history_recorded_rejection"), t("history_effective_revision"),
      t("history_isolation_quality"), t("history_requested_ul"), t("history_reserved_ul"),
      t("history_common_meter_ul"), t("history_estimated_destination_ul"), t("history_uncertain_ul")]) {
      const th = document.createElement("th"); th.textContent = label; header.appendChild(th);
    }
    head.appendChild(header); table.appendChild(head);
    const body = document.createElement("tbody");
    for (const entry of rows) {
      const tr = document.createElement("tr");
      tr.setAttribute("title", historyFormat("history_monotonic_title", {
        accepted: entry.accepted_us ?? t("status_unknown"), started: entry.started_us ?? t("status_unknown"),
        finished: entry.finished_us ?? t("status_unknown"),
      }));
      for (const value of [entry.id, entry.zone_id, historyTrigger(entry.trigger),
        historyPhase(entry.phase) + " / " + historyOutcome(entry.outcome), t("history_rejection_" + entry.rejection),
        entry.effective_revision, t("history_isolation_" + entry.isolation_quality), quantity(entry.requested_ul), quantity(entry.reserved_ul),
        quantity(entry.common_meter_ul), quantity(entry.estimated_destination_ul), quantity(entry.uncertain_ul)]) {
        const td = document.createElement("td"); td.textContent = value; tr.appendChild(td);
      }
      body.appendChild(tr);
    }
    table.appendChild(body); tableRoot.appendChild(table);
  }
  function validateFiltered(page, filterSet) {
    const filters = page.filters, range = page.range, scan = page.scan;
    if (page.filtered !== true || !filters || filters.applied !== true || !range || !scan ||
        !historyFilterSame(filterSet.zone_id, filters.zone_id) ||
        !historyFilterSameNumber(filterSet.trigger, filters.trigger) ||
        !historyFilterSameNumber(filterSet.outcome, filters.outcome))
      throw new Error(t("history_error_filtered_snapshot"));
    const ranged = filterSet.start !== null || filterSet.end !== null;
    if (range.applied !== ranged || range.field !== "accepted_us" || range.semantics !== "[start,end)" ||
        range.time_basis !== "per_operation_monotonic_us_not_utc" || range.utc !== false ||
        !historyFilterSame(filterSet.start, range.start) || !historyFilterSame(filterSet.end, range.end) ||
        scan.scope !== "bounded_recent_projection" || !Number.isInteger(scan.limit) || scan.limit <= 0 ||
        !Number.isInteger(scan.scanned) || scan.scanned < 0 || scan.scanned > scan.limit || scan.scanned > 8 ||
        scan.matched !== page.total_projected || scan.matched > scan.scanned ||
        (scan.scanned === 0) !== (page.retained_highwater_id === "0") ||
        scan.truncated !== false || scan.retained_gap !== true ||
        scan.complete !== false)
      throw new Error(t("history_error_filtered_snapshot"));
    for (const entry of page.entries) {
      if ((filterSet.zone_id !== null && entry.zone_id !== filterSet.zone_id) ||
          (filterSet.trigger !== null && entry.trigger !== Number(filterSet.trigger)) ||
          (filterSet.outcome !== null && entry.outcome !== Number(filterSet.outcome)) ||
          (filterSet.start !== null && (entry.accepted_us === null ||
            historyIdLess(entry.accepted_us, filterSet.start))) ||
          (filterSet.end !== null && (entry.accepted_us === null ||
            !historyIdLess(entry.accepted_us, filterSet.end))))
        throw new Error(t("history_error_filtered_record"));
    }
  }
  function validate(page, offset, pinned, preceding = rows, pin = { generation, authority, total, highwater, scanned: projectedTotal }, filterSet = null) {
    if (!page || page.source !== "owner" || page.read_only !== true || page.complete_history !== false ||
        page.coverage !== "recent_owner_projection" || !/^[0-9a-f]{32}$/.test(page.authority || "") ||
        page.authority === "0".repeat(32) ||
        !/^[0-9a-f]{64}$/.test(page.generation || "") || !Number.isInteger(page.total_projected) ||
        page.total_projected < 0 || page.total_projected > 8 || page.offset !== offset || offset > page.total_projected ||
        !Array.isArray(page.entries) || page.entries.length > 4 || !historyUint(page.retained_highwater_id) ||
        page.entries.length !== Math.min(4, page.total_projected - offset) ||
        page.next_offset !== (offset + page.entries.length < page.total_projected ? offset + page.entries.length : null) ||
        (pinned && (page.generation !== pin.generation || page.authority !== pin.authority ||
          page.total_projected !== pin.total || page.retained_highwater_id !== pin.highwater)))
      throw new Error(t("history_error_changed_snapshot"));
    let previous = offset && preceding.length ? preceding[preceding.length - 1].id : null;
    for (const entry of page.entries) {
      if (!historyRecordValid(entry) ||
          (previous && !historyIdLess(entry.id, previous)) || historyIdLess(page.retained_highwater_id, entry.id))
        throw new Error(t("history_error_record"));
      previous = entry.id;
    }
    const filtered = filterSet && historyFiltersActive(filterSet);
    if (!filtered && !offset && page.entries.length && page.entries[0].id !== page.retained_highwater_id)
      throw new Error(t("history_error_highwater"));
    if (!filtered && !page.total_projected && page.retained_highwater_id !== "0") throw new Error(t("history_error_empty"));
    if (filtered) {
      validateFiltered(page, filterSet);
      if (pinned && page.scan.scanned !== pin.scanned) throw new Error(t("history_error_changed_snapshot"));
    } else if (page.filtered === true) throw new Error(t("history_error_unexpected_filtered"));
  }
  async function lookupOperation() {
    if (loadGeneration !== historyLoadGeneration || document.hidden) return;
    clearLookup();
    const id = lookupInput.value;
    if (!historyUint(id, false)) { lookupNotice.textContent = t("history_lookup_invalid_id"); return; }
    const token = lookupSequence, controller = new AbortController(); lookupController = controller;
    const live = () => loadGeneration === historyLoadGeneration && token === lookupSequence && lookupInput.value === id;
    lookupButton.disabled = true; lookupNotice.textContent = t("history_lookup_loading");
    const identify = async () => {
      const observed = await ownerHistoryRequest("/operations/authority", controller.signal);
      if (!historyAuthorityValid(observed)) throw new Error(t("history_lookup_unavailable"));
      return observed.identity;
    };
    try {
      const pin = await identify();
      if (!live() || controller.signal.aborted || document.hidden) return;
      if (authority && authority !== pin) throw new Error(t("history_lookup_changed"));
      let data, missing = false;
      try { data = await ownerHistoryRequest("/operations?id=" + id, controller.signal); }
      catch (e) {
        if (historyRetainedMissing(e)) missing = true;
        else throw e;
      }
      if (!live() || controller.signal.aborted || document.hidden) return;
      const after = await identify();
      if (!live() || controller.signal.aborted || document.hidden) return;
      if (pin !== after || (authority && authority !== pin)) throw new Error(t("history_lookup_changed"));
      if (missing) { lookupNotice.textContent = t("history_lookup_absent"); return; }
      if (!historyRetainedValid(data, id, pin))
        throw new Error(t("history_lookup_invalid_evidence"));
      lookupResult.appendChild(renderHistoryRetained(data)); lookupNotice.textContent = t("history_lookup_found");
    } catch (e) {
      if (live() && !controller.signal.aborted) lookupNotice.textContent = t("history_lookup_unavailable") + ": " + e.message;
    } finally {
      if (live()) {
        lookupController = null; lookupButton.disabled = false;
        if (document.hidden) lookupNotice.textContent = t("history_lookup_unavailable");
      }
    }
  }
  async function loadBudget() {
    cancelBudget(false);
    const token = budgetSequence, controller = new AbortController(), pin = authority;
    const url = typeof window === "undefined" ? null : window.location.href;
    budgetController = controller;
    const live = () => token === budgetSequence && !controller.signal.aborted &&
      loadGeneration === historyLoadGeneration && authority === pin &&
      (typeof window === "undefined" || (window.location.hash === "#history" && window.location.href === url));
    budgetRoot.textContent = t("history_owner_loading");
    try {
      const data = await ownerHistoryRequest("/budget", controller.signal);
      if (!live()) return;
      const fields = ["protected_reserve_ul", "capacity_ul", "lifetime_conservative_charge_ul"];
      if (data.source !== "durable_ledger" || data.authority !== pin ||
          typeof data.ready !== "boolean" || typeof data.durable !== "boolean" ||
          fields.some(field => !historyUint(data[field])) ||
          (data.tank_known ? !historyUint(data.inventory_ul) : data.inventory_ul !== null) ||
          typeof data.tank_known !== "boolean" ||
          typeof data.uncertain !== "boolean" || typeof data.lifetime_charge_saturated !== "boolean")
        throw new Error(t("history_error_ledger_unavailable"));
      budgetRoot.innerHTML = ""; budgetRoot.textContent = "";
      const list = document.createElement("dl");
      for (const [label, value] of [
        [t("history_budget_ledger_ready"), String(data.ready)],
        [t("history_budget_durable_journal"), String(data.durable)],
        [t("history_budget_inventory_known"), String(data.tank_known)],
        [t("history_budget_uncertain"), String(data.uncertain)],
        [t("history_budget_ledger_inventory"), quantity(data.inventory_ul)],
        [t("history_budget_protected_reserve"), quantity(data.protected_reserve_ul)],
        [t("history_budget_capacity"), quantity(data.capacity_ul)],
        [t("history_budget_lifetime_charge"), quantity(data.lifetime_conservative_charge_ul)],
        [t("history_budget_charge_saturated"), String(data.lifetime_charge_saturated)]]) {
        const dt = document.createElement("dt"), dd = document.createElement("dd"); dt.textContent = label; dd.textContent = value;
        list.appendChild(dt); list.appendChild(dd);
      }
      budgetRoot.appendChild(list);
    } catch (e) { if (live()) budgetRoot.textContent = t("history_owner_unavailable") + ": " + e.message; }
    finally { if (budgetController === controller) budgetController = null; }
  }
  function readFilterSet() {
    return historyValidateFilters({ zone_id: zoneInput.value, trigger: triggerSelect.value,
      outcome: outcomeSelect.value, start: startInput.value, end: endInput.value });
  }
  function setFilterInputs(filters) {
    zoneInput.value = filters.zone_id ?? ""; triggerSelect.value = filters.trigger ?? "";
    outcomeSelect.value = filters.outcome ?? ""; startInput.value = filters.start ?? ""; endInput.value = filters.end ?? "";
  }
  function renderFilterStatus(page) {
    if (!historyFiltersActive(appliedFilters)) {
      filterNotice.textContent = t("history_filters_none"); return;
    }
    const parts = [];
    if (appliedFilters.zone_id !== null) parts.push(t("history_filters_zone") + "=" + appliedFilters.zone_id);
    if (appliedFilters.trigger !== null) parts.push(t("history_filters_trigger") + "=" + historyTrigger(appliedFilters.trigger));
    if (appliedFilters.outcome !== null) parts.push(t("history_filters_outcome") + "=" + historyOutcome(appliedFilters.outcome));
    if (appliedFilters.start !== null || appliedFilters.end !== null)
      parts.push(t("history_filters_range") + "=[" + (appliedFilters.start ?? t("history_filters_unbounded")) + "," +
        (appliedFilters.end ?? t("history_filters_unbounded")) + ")");
    const scan = page.scan;
    filterNotice.textContent = t("history_filters_applied") + ": " + parts.join("; ") + ". " +
      t("history_filters_time_basis") + " " + t("history_filters_scan") + ": limit=" + scan.limit +
      ", scanned=" + scan.scanned + ", matched=" + scan.matched + ", retained_gap=" + String(scan.retained_gap) +
      ", complete=" + String(scan.complete) + ". " + t("history_filters_incomplete");
  }
  async function loadPage(offset, token, options = {}) {
    if (!current(token) || pendingPage !== null) return false;
    const request = new AbortController(); pendingPage = request;
    const filterSet = options.filters || appliedFilters;
    const generationPin = options.generation !== undefined ? options.generation : generation;
    const preserveOnFailure = options.preserveOnFailure === true;
    const active = historyFiltersActive(filterSet);
    if (offset === 0) cancelBudget();
    discardExport();
    refresh.disabled = more.disabled = review.disabled = csv.disabled = json.disabled = true;
    try {
      const page = await ownerHistoryRequest(historyPath(offset, filterSet, generationPin), request.signal);
      if (!current(token)) return false;
      if (offset > 0) validate(page, offset, true, rows,
        { generation: generationPin, authority, total, highwater, scanned: projectedTotal }, filterSet);
      else validate(page, 0, false, [], undefined, filterSet);
      discardExport();
      rows = offset ? rows.concat(page.entries) : page.entries;
      generation = page.generation; authority = page.authority; total = page.total_projected;
      projectedTotal = active ? page.scan.scanned : page.total_projected;
      next = page.next_offset; highwater = page.retained_highwater_id; appliedFilters = filterSet;
      renderRows(); renderFilterStatus(page); filterError.textContent = "";
      if (active && total === 0 && offset === 0) notice.textContent = t("history_filters_empty");
      else notice.textContent = rows.length + " / " + total + " " +
        (active ? t("history_filters_count") : t("history_owner_count"));
      return true;
    } catch (e) {
      if (!current(token)) return false;
      if (preserveOnFailure && offset === 0) {
        if (options.discardGeneration !== false) { generation = null; next = null; }
        filterError.textContent = t("history_filters_failed_previous") + ": " + e.message;
        notice.textContent = t("history_filters_scope_retained");
      } else {
        cancelBudget(false);
        rows = []; generation = authority = highwater = null; next = null; projectedTotal = 0; renderRows();
        budgetRoot.textContent = t("history_owner_unavailable");
        filterError.textContent = "";
        notice.textContent = e.status === 409 ? t("history_owner_changed") : t("history_owner_unavailable") + ": " + e.message;
      }
      return false;
    } finally {
      if (pendingPage === request) {
        pendingPage = null;
        if (current(token)) updateOperationControls();
      }
    }
  }
  async function applyFilters() {
    if (loadGeneration !== historyLoadGeneration) return;
    const token = startSequence();
    clearLookup(); discardExport();
    let filterSet;
    try { filterSet = readFilterSet(); }
    catch (e) {
      filterError.textContent = e.message;
      notice.textContent = rows.length ? t("history_filters_scope_retained") : t("history_owner_unavailable");
      updateOperationControls();
      return;
    }
    const preserve = rows.length > 0;
    notice.textContent = t("history_owner_loading");
    const ok = await loadPage(0, token, { filters: filterSet, generation: null,
      preserveOnFailure: preserve, discardGeneration: true });
    if (ok && current(token)) {
      historyWriteUrl(filterSet);
      sequenceUrl = typeof window === "undefined" ? null : window.location.href;
      updateOperationControls();
      if (authority) await loadBudget();
    }
  }
  async function onHistoryPopState() {
    if (loadGeneration !== historyLoadGeneration) return;
    const token = startSequence();
    cancelBudget(); clearLookup(); discardExport();
    if (window.location.hash !== "#history") { updateOperationControls(); return; }
    let filters;
    try { filters = historyUrlFilters(); }
    catch (e) {
      filterError.textContent = t("history_filters_invalid_url") + ": " + e.message;
      notice.textContent = t("history_filters_scope_retained");
      updateOperationControls();
      return;
    }
    setFilterInputs(filters);
    notice.textContent = t("history_owner_loading");
    const ok = await loadPage(0, token, { filters, generation: null, preserveOnFailure: true, discardGeneration: false });
    if (ok && current(token) && authority) await loadBudget();
  }
  function reviewExport() {
    if (pendingPage !== null || !current(sequence) || !scopeMatchesUrl() || document.hidden || review.disabled || !generation) return;
    discardExport();
    const exportFilters = { ...appliedFilters };
    const filtered = historyFiltersActive(exportFilters);
    const pin = { generation, authority, total: filtered ? total : projectedTotal, highwater, scanned: projectedTotal };
    const ranged = exportFilters.start !== null || exportFilters.end !== null;
    exportReview = { exportFilters, filtered, pin, ranged, token: sequence };
    csv.hidden = json.hidden = false;
    const any = t("history_filters_any"), unbounded = t("history_filters_unbounded");
    exportScope.textContent = t("history_export_scope") + ": " +
      t("history_filters_zone") + "=" + (exportFilters.zone_id ?? any) + "; " +
      t("history_filters_trigger") + "=" + (exportFilters.trigger === null ? any : historyTrigger(exportFilters.trigger)) + "; " +
      t("history_filters_outcome") + "=" + (exportFilters.outcome === null ? any : historyOutcome(exportFilters.outcome)) + "; " +
      t("history_filters_range") + "=[" + (exportFilters.start ?? unbounded) + "," + (exportFilters.end ?? unbounded) + "). " +
      t("history_export_pin") + ": " + pin.authority + " / " + pin.generation + " / " + pin.highwater + "; " +
      t("history_export_matching") + ": " + pin.total + ". " + t("history_export_coverage") + " " +
      t("history_export_record_time") + " " + t(ranged ? "history_export_range_unknown_excluded" : "history_export_range_not_applied");
    reviewPanel.hidden = false;
  }
  async function prepareExport(format) {
    if (pendingPage !== null || !exportReview || !current(exportReview.token) || !scopeMatchesUrl() || document.hidden || csv.disabled || json.disabled) return;
    const { exportFilters, filtered, pin, ranged } = exportReview, exported = [];
    const initiatedWithFocus = document.activeElement === (format === "csv" ? csv : json);
    exportReview = null;
    exportStatus.textContent = t("history_owner_export_loading");
    if (initiatedWithFocus) exportStatus.focus();
    csv.hidden = json.hidden = true;
    const token = startSequence(), controller = new AbortController();
    exportController = controller;
    refresh.disabled = false; more.disabled = review.disabled = csv.disabled = json.disabled = true;
    try {
      let offset = 0;
      do {
        let path = historyPath(offset, exportFilters, pin.generation);
        /* Exports always pin the generation, even on the first page. */
        if (!path.includes("generation=")) path += "&generation=" + pin.generation;
        const page = await ownerHistoryRequest(path, controller.signal);
        if (!current(token) || controller.signal.aborted || document.hidden) return;
        validate(page, offset, true, exported, pin, filtered ? exportFilters : null);
        exported.push(...page.entries);
        exportStatus.textContent = t("history_owner_export_loading") + " " + exported.length + " / " + pin.total + " " + t("history_export_validated");
        offset = page.next_offset;
      } while (offset !== null);
      const fields = ["id", "zone_id", "trigger", "phase", "outcome", "rejection", "effective_revision", "isolation_quality", "requested_ul", "reserved_ul",
        "common_meter_ul", "estimated_destination_ul", "uncertain_ul", "accepted_us", "started_us", "finished_us"];
      const entries = exported.map(entry => Object.fromEntries(fields.map(key => [key, entry[key]])));
      const metadata = { schema: "irr.owner.recent-operations.export.v1", source: "owner",
        coverage: "recent_owner_projection", complete_history: false, authority: pin.authority,
        generation: pin.generation, retained_highwater_id: pin.highwater, total_projected: pin.total,
        filters: filtered ? JSON.stringify(exportFilters) : "none",
        filter_time_basis: ranged ? "per_operation_monotonic_us_not_utc" : "not_applied",
        accepted_us_unknown_policy: ranged ? "excluded_when_range_applied" : "not_filtered_by_accepted_time",
        exported_count: entries.length, time_basis: "per_operation_monotonic_us_not_utc", volume_unit: "uL",
        measurement_scope: "common_meter_not_destination_receipt",
        isolation_scope: "recorded_evidence_not_live_safety_guarantee",
        electrical_evidence_scope: "not_hydraulic_isolation_or_mechanical_closure" };
      /* Formula-safe: a leading =,+,-,@ or control character cannot become a formula. */
      const cell = value => {
        if (value === null || value === undefined) return "";
        let text = String(value);
        if (/^[=+\-@\t\r]/.test(text)) text = "'" + text;
        return '"' + text.replace(/"/g, '""') + '"';
      };
      const body = format === "json" ? JSON.stringify({ ...metadata, entries }, null, 2) + "\n" :
        Object.entries(metadata).map(([key, value]) => ["# " + key, value].map(cell).join(",")).join("\r\n") +
        "\r\n\r\n" + fields.map(cell).join(",") + "\r\n" +
        entries.map(entry => fields.map(key => cell(entry[key])).join(",") + "\r\n").join("");
      if (!current(token) || controller.signal.aborted || document.hidden) return;
      exportUrl = URL.createObjectURL(new Blob([body], { type: format === "json" ? "application/json" : "text/csv;charset=utf-8" }));
      download.href = exportUrl;
      download.download = "recent-owner-operations-" + pin.authority + "-" + pin.generation + "." + format;
      download.hidden = false;
      exportStatus.textContent = entries.length + " " + t("history_owner_export_ready");
      if (document.activeElement === exportStatus) download.focus();
      loadBudget();
    } catch (e) {
      if (!current(token) || controller.signal.aborted || document.hidden) return;
      discardExport();
      cancelBudget();
      rows = []; generation = authority = highwater = null; next = null; renderRows();
      budgetRoot.textContent = t("history_owner_unavailable");
      notice.textContent = e.status === 409 ? t("history_owner_changed") : t("history_owner_unavailable") + ": " + e.message;
      exportStatus.textContent = e.status === 409 ? t("history_export_conflict") : t("history_export_failed") + ": " + e.message;
    } finally {
      if (current(token)) {
        exportController = null; updateOperationControls();
      }
    }
  }
  async function refreshAll() {
    if (loadGeneration !== historyLoadGeneration) return;
    let filters;
    try {
      if (typeof window !== "undefined" && window.location.hash !== "#history") return;
      filters = typeof window === "undefined" ? appliedFilters : historyUrlFilters();
    } catch (e) { return; }
    const token = startSequence();
    clearLookup(); discardExport();
    if (!scopeMatchesUrl()) setFilterInputs(filters);
    const preserve = rows.length > 0;
    notice.textContent = t("history_owner_loading");
    const ok = await loadPage(0, token, { filters, generation: null,
      preserveOnFailure: preserve, discardGeneration: false });
    if (ok && current(token) && authority) await loadBudget();
  }
  refresh.addEventListener("click", refreshAll);
  more.addEventListener("click", () => scopeMatchesUrl() && next !== null && loadPage(next, sequence));
  filterForm.addEventListener("submit", event => { event.preventDefault(); return applyFilters(); });
  for (const input of [zoneInput, triggerSelect, outcomeSelect, startInput, endInput]) {
    const cancelExport = () => {
      const hadExport = exportController !== null || exportUrl !== null || exportReview !== null;
      const cancelled = exportStatus.textContent === t("history_export_cancelled");
      discardExport();
      if (hadExport || cancelled) exportStatus.textContent = t("history_export_cancelled");
      updateOperationControls();
    };
    input.addEventListener("input", cancelExport); input.addEventListener("change", cancelExport);
  }
  review.addEventListener("click", reviewExport);
  csv.addEventListener("click", () => prepareExport("csv"));
  json.addEventListener("click", () => prepareExport("json"));
  lookupForm.addEventListener("submit", event => { event.preventDefault(); return lookupOperation(); });
  lookupInput.addEventListener("input", clearLookup); lookupInput.addEventListener("change", clearLookup);
  if (typeof window !== "undefined") window.addEventListener("popstate", onHistoryPopState);
  try {
    const urlFilters = typeof window === "undefined" && historyOwnerFilterState ? appliedFilters : historyUrlFilters();
    if (!historyOwnerFilterState || JSON.stringify(urlFilters) !== JSON.stringify(appliedFilters)) setFilterInputs(urlFilters);
    appliedFilters = urlFilters;
    await refreshAll();
  } catch (e) {
    refresh.disabled = more.disabled = review.disabled = csv.disabled = json.disabled = true;
    filterError.textContent = t("history_filters_invalid_url") + ": " + e.message;
  }
  if (loadGeneration === historyLoadGeneration) await loadCanonicalUsage();
}

function currentEpochSeconds() {
  return Math.floor(Date.now() / 1000);
}

function historyRollingRangeAvailable(token) {
  return typeof token === "string" &&
    Object.prototype.hasOwnProperty.call(historyRangeSeconds, token);
}

function historyCalendarRangeAvailable(token) {
  return typeof token === "string" && historyCalendarRanges.has(token);
}

function historyRangeAvailable(token) {
  return historyRollingRangeAvailable(token) || historyCalendarRangeAvailable(token);
}

function historyRangeKind(token) {
  if (historyCalendarRangeAvailable(token)) return "calendar";
  if (historyRollingRangeAvailable(token)) return "rolling";
  return historyRangeTokenSeconds(token) === null ? "unknown" : "rolling";
}

function historyScaleForToken(token) {
  if (typeof token !== "string" || token === "") return null;
  return HISTORY_SCALES.find(item => item.calendar === token || item.token === token) || null;
}

function historyScaleResolvedToken(scale) {
  if (!scale) return null;
  if (scale.calendar && historyCalendarRangeAvailable(scale.calendar)) return scale.calendar;
  if (scale.token && historyRollingRangeAvailable(scale.token)) return scale.token;
  return null;
}

function historyScaleAvailable(token) {
  return historyRangeAvailable(token);
}

function syncHistoryRangeFields() {
  const fields = historyChartFields;
  if (!fields) return;
  const token = fields.range.select.value;
  const calendar = historyCalendarRangeAvailable(token);
  fields.start.input.disabled = token !== "";
  fields.end.input.disabled = calendar;
  if (historyRangeNoteEl) historyRangeNoteEl.textContent = token === "" ?
    t("history_telemetry_range_hint") :
    calendar ? t("history_telemetry_range_calendar_selected_hint") :
      t("history_telemetry_range_rolling_hint");
}

function updateHistoryModeControls(focusMode) {
  for (const mode of HISTORY_VIEW_MODES) {
    const button = historyModeButtons[mode];
    if (!button) continue;
    const active = historyViewMode === mode;
    button.setAttribute("aria-checked", active ? "true" : "false");
    button.tabIndex = active ? 0 : -1;
    button.className = "mode-button" + (active ? " active" : "");
    if (active && focusMode && typeof button.focus === "function") button.focus();
  }
  if (historyModeGroupEl) historyModeGroupEl.setAttribute("aria-label", t("history_mode_group"));
}

function historyScaleUnavailableReason(scale) {
  if (scale.calendar && !historyCalendarRangeAvailable(scale.calendar))
    return t("history_scale_calendar_unavailable");
  return t("history_scale_unavailable");
}

function updateHistoryScaleControls() {
  for (const scale of HISTORY_SCALES) {
    const button = historyScaleButtons[scale.key];
    if (!button) continue;
    const resolved = historyScaleResolvedToken(scale);
    const available = resolved !== null;
    button.disabled = !available;
    button.setAttribute("aria-disabled", available ? "false" : "true");
    const active = available && historyCommittedScale === resolved;
    button.setAttribute("aria-pressed", active ? "true" : "false");
    button.className = "scale-button" + (active ? " active" : "");
    button.title = available ? "" : historyScaleUnavailableReason(scale);
  }
  if (historyScaleNoteEl) {
    historyScaleNoteEl.textContent = historyCalendarRanges.size ?
      t("history_scale_calendar_note") : t("history_scale_unsupported_note");
  }
}

function updateHistoryViewVisibility() {
  const history = historyViewMode === "history";
  const now = historyViewMode === "now";
  const table = historyViewMode === "table";
  if (historyChartPanelEl) historyChartPanelEl.hidden = table;
  if (historyScaleGroupEl) historyScaleGroupEl.hidden = !history;
  if (historyScaleNoteEl) historyScaleNoteEl.hidden = !history;
  if (historyRangeFieldEl) historyRangeFieldEl.hidden = !history;
  if (historyStartFieldEl) historyStartFieldEl.hidden = !history;
  if (historyEndFieldEl) historyEndFieldEl.hidden = !history;
  if (historyNowBarEl) historyNowBarEl.hidden = !now;
  if (historyTablePanelEl) historyTablePanelEl.hidden = !table;
  if (historySeriesModeGroupEl) historySeriesModeGroupEl.hidden = !history;
  if (historySeriesFieldsEl) historySeriesFieldsEl.hidden = !history || historySeriesMode !== "multi";
}

function updateHistorySeriesModeControls(focusMode) {
  for (const mode of HISTORY_SERIES_MODES) {
    const button = historySeriesModeButtons[mode];
    if (!button) continue;
    const active = historySeriesMode === mode;
    button.setAttribute("aria-checked", active ? "true" : "false");
    button.tabIndex = active ? 0 : -1;
    button.className = "mode-button" + (active ? " active" : "");
    if (active && focusMode && typeof button.focus === "function") button.focus();
  }
  if (historySeriesModeGroupEl)
    historySeriesModeGroupEl.setAttribute("aria-label", t("history_series_mode_group"));
  if (historyChartFields) {
    historyChartFields.device.hidden = historySeriesMode === "multi";
    historyChartFields.sensor.hidden = historySeriesMode === "multi";
  }
  if (historySeriesFieldsEl)
    historySeriesFieldsEl.hidden = historyViewMode !== "history" || historySeriesMode !== "multi";
  updateHistorySeriesMore();
  updateHistoryDownloadControls();
}

function historySeriesPairField(labelText, value, device) {
  const lab = document.createElement("label");
  lab.className = "field";
  const span = document.createElement("span");
  span.textContent = labelText;
  const input = document.createElement("input");
  input.type = "text";
  input.inputMode = "numeric";
  input.maxLength = 20;
  input.value = value || "";
  input.placeholder = device ? "1" : "3";
  lab.appendChild(span);
  lab.appendChild(input);
  lab.input = input;
  return lab;
}

function renderHistorySeriesRows() {
  if (!historySeriesRowsEl) return;
  historySeriesRowsEl.innerHTML = "";
  historySeriesRowsEl.textContent = "";
  historySeriesPairs.forEach((pair, index) => {
    const row = document.createElement("div");
    row.className = "inline-form";
    const device = historySeriesPairField(t("history_series_device"), pair.device, true);
    const sensor = historySeriesPairField(t("history_series_sensor"), pair.sensor, false);
    const remove = document.createElement("button");
    remove.type = "button";
    remove.textContent = t("history_series_remove");
    remove.disabled = historySeriesPairs.length <= 1;
    remove.addEventListener("click", () => historySeriesRemoveRow(index));
    row.fields = { device, sensor, remove };
    row.appendChild(device);
    row.appendChild(sensor);
    row.appendChild(remove);
    historySeriesRowsEl.appendChild(row);
  });
  if (historySeriesAddEl) historySeriesAddEl.disabled = historySeriesPairs.length >= HISTORY_SERIES_MAX;
}

function syncHistorySeriesPairs() {
  if (!historySeriesRowsEl) return;
  historySeriesPairs = Array.from(historySeriesRowsEl.children, row => ({
    device: row.fields.device.input.value,
    sensor: row.fields.sensor.input.value,
  }));
}

function historySeriesAddRow() {
  syncHistorySeriesPairs();
  if (historySeriesPairs.length >= HISTORY_SERIES_MAX) {
    if (historySeriesStatusEl)
      historySeriesStatusEl.textContent = t("history_telemetry_outcome_series_too_many");
    return;
  }
  historySeriesPairs.push({ device: "", sensor: "" });
  renderHistorySeriesRows();
}

function historySeriesRemoveRow(index) {
  syncHistorySeriesPairs();
  if (historySeriesPairs.length <= 1) {
    if (historySeriesStatusEl) historySeriesStatusEl.textContent = t("history_series_limit");
    return;
  }
  historySeriesPairs.splice(index, 1);
  renderHistorySeriesRows();
}

function setHistorySeriesMode(mode, focusMode) {
  if (!HISTORY_SERIES_MODES.includes(mode)) return null;
  if (mode === historySeriesMode) {
    updateHistorySeriesModeControls(Boolean(focusMode));
    return null;
  }
  syncHistorySeriesPairs();
  historySeriesMode = mode;
  historyHistorySeriesMode = mode;
  cancelHistoryChart();
  discardHistoryDownload();
  historyClearSelection();
  if (historySeriesStatusEl) historySeriesStatusEl.textContent = "";
  if (mode === "single") {
    setHistoryDownloadStatus(t("history_download_waiting"));
  }
  updateHistorySeriesModeControls(Boolean(focusMode));
  updateHistoryViewVisibility();
  updateHistoryDownloadControls();
  if (historyViewMode === "history" && historyChartStatus)
    historyChartStatus.textContent = t("history_telemetry_load_draft");
  return null;
}

function historySubmitChart(start, end, bucket, rangeToken) {
  if (historySeriesMode === "multi")
    return loadMultiChart(start, end, bucket, undefined, rangeToken);
  const fields = historyChartFields;
  return loadChart(start, end, bucket,
    fields ? fields.device.input.value.trim() : "",
    fields ? fields.sensor.input.value.trim() : "", rangeToken);
}

function updateHistoryNowIndicator() {
  if (historyNowLiveEl) {
    historyNowLiveEl.textContent = historyNowPaused ? t("history_now_paused") : t("history_now_live");
    historyNowLiveEl.className = "live-indicator " + (historyNowPaused ? "paused" : "live");
  }
  if (historyNowResumeEl) historyNowResumeEl.hidden = !historyNowPaused;
}

function updateHistoryNowWindow(range) {
  if (!historyNowWindowEl) return;
  if (!range) {
    historyNowWindowEl.textContent = t("history_now_window_unknown");
    return;
  }
  const seconds = range.end - range.start;
  historyNowWindowEl.textContent = t("history_now_window") + ": [" + range.start + ", " +
    range.end + ") " + range.basis + " \u00b7 " + seconds + " s";
}

function pauseHistoryNow(note) {
  if (historyViewMode !== "now" || historyNowPaused) return;
  historyNowPaused = true;
  ++historyNowCycle;
  stopHistoryNowTimer();
  if (historyChartController) {
    cancelHistoryChart();
    if (historyCanvas) historyCanvas.hidden = historyCommittedHidden;
    if (historyChartStatus) historyChartStatus.textContent = historyCommittedStatus;
    updateHistoryDownloadControls();
  }
  updateHistoryNowIndicator();
  if (historyNowNoteEl) historyNowNoteEl.textContent = note || t("history_now_paused_note");
}

function resumeHistoryNow() {
  if (historyViewMode !== "now") return null;
  if (historyNowNoteEl) historyNowNoteEl.textContent = "";
  historyNowPaused = false;
  updateHistoryNowIndicator();
  return refreshHistoryNow();
}

function scheduleHistoryNow() {
  stopHistoryNowTimer();
  if (historyViewMode !== "now" || historyNowPaused) return;
  if (typeof document !== "undefined" && document.hidden === true) return;
  historyNowTimer = setTimeout(() => {
    historyNowTimer = null;
    refreshHistoryNow();
  }, HISTORY_NOW_REFRESH_MS);
  if (historyNowTimer && typeof historyNowTimer.unref === "function") historyNowTimer.unref();
}

async function refreshHistoryNow() {
  if (historyViewMode !== "now" || historyNowPaused) return null;
  if (typeof document !== "undefined" && document.hidden === true) return null;
  ++historyNowCycle;
  const cycle = historyNowCycle;
  const fields = historyChartFields;
  if (!fields) return null;
  const result = await loadChart(null, currentEpochSeconds(),
    Number(fields.bucket.input.value), fields.device.input.value.trim(),
    fields.sensor.input.value.trim(), HISTORY_NOW_RANGE);
  if (cycle !== historyNowCycle || historyViewMode !== "now" || historyNowPaused) return result;
  if (result === true) scheduleHistoryNow();
  else if (result === false) pauseHistoryNow(t("history_now_failure_paused"));
  return result;
}

function applyHistoryScale(requestedToken) {
  const fields = historyChartFields;
  if (!fields) return Promise.resolve(null);
  const token = requestedToken !== null && historyScaleAvailable(requestedToken) ? requestedToken : null;
  if (token === null) {
    if (historyChartStatus) historyChartStatus.textContent = t("history_telemetry_load_draft");
    return Promise.resolve(null);
  }
  fields.range.select.value = token;
  syncHistoryRangeFields();
  const bucket = Number(fields.bucket.input.value);
  if (historyCalendarRangeAvailable(token)) {
    fields.end.input.value = "";
    return historySubmitChart(null, null, bucket, token);
  }
  const end = currentEpochSeconds();
  fields.end.input.value = String(end);
  return historySubmitChart(null, end, bucket, token);
}

function selectHistoryScale(scale) {
  if (historyViewMode !== "history" || !scale) return null;
  const token = historyScaleResolvedToken(scale);
  if (token === null) return null;
  return applyHistoryScale(token);
}

function setHistoryMode(mode, focusMode) {
  if (!HISTORY_VIEW_MODES.includes(mode)) return null;
  if (mode === historyViewMode) {
    updateHistoryModeControls(Boolean(focusMode));
    return null;
  }
  if (historyViewMode === "history") {
    syncHistorySeriesPairs();
    historyHistorySeriesMode = historySeriesMode;
  }
  historyViewMode = mode;
  historySeriesMode = mode === "history" ? historyHistorySeriesMode : "single";
  historyNowPaused = false;
  ++historyNowCycle;
  stopHistoryNowTimer();
  cancelHistoryCurrent();
  cancelHistoryChart();
  discardHistoryDownload();
  historyClearSelection();
  if (historyDownloadStatusEl) setHistoryDownloadStatus(t("history_download_cleared"));
  updateHistoryModeControls(Boolean(focusMode));
  updateHistorySeriesModeControls();
  updateHistoryViewVisibility();
  updateHistoryNowIndicator();
  updateHistoryDownloadControls();
  if (mode === "history") {
    if (historyChartStatus) historyChartStatus.textContent = t("history_telemetry_load_draft");
    return null;
  }
  if (mode === "now") {
    if (historyNowWindowEl) historyNowWindowEl.textContent = t("history_now_window_loading");
    if (historyNowNoteEl) historyNowNoteEl.textContent = "";
    return refreshHistoryNow();
  }
  return loadHistoryCurrentValues();
}

function handleHistoryVisibility() {
  const hidden = typeof document !== "undefined" && document.hidden === true;
  if (hidden) {
    stopHistoryNowTimer();
    discardHistoryDownload();
    if (historyDownloadStatusEl) setHistoryDownloadStatus(t("history_download_cleared"));
    if (historyViewMode === "now") cancelHistoryChart();
    updateHistoryDownloadControls();
    return;
  }
  updateHistoryDownloadControls();
  if (historyViewMode === "now" && !historyNowPaused) refreshHistoryNow();
}

function installHistoryVisibility() {
  if (historyVisibilityHandler) return;
  if (typeof document === "undefined" || typeof document.addEventListener !== "function") return;
  historyVisibilityHandler = handleHistoryVisibility;
  document.addEventListener("visibilitychange", historyVisibilityHandler);
}

function removeHistoryVisibility() {
  if (!historyVisibilityHandler) return;
  if (typeof document !== "undefined" && typeof document.removeEventListener === "function")
    document.removeEventListener("visibilitychange", historyVisibilityHandler);
  historyVisibilityHandler = null;
}

function validateHistoryCurrent(data) {
  if (!data || typeof data !== "object" || Array.isArray(data)) return false;
  if (!Number.isSafeInteger(data.uptime_s) || data.uptime_s < 0) return false;
  const valid = data.valid;
  if (!valid || typeof valid !== "object" || Array.isArray(valid)) return false;
  if (["battery", "flow", "capacity"].some(key => typeof valid[key] !== "boolean")) return false;
  const integerOrNull = value => value === null || value === undefined ||
    (Number.isSafeInteger(value) && value >= 0);
  if (!integerOrNull(data.battery_pct) || !integerOrNull(data.flow_ml_min) ||
      !integerOrNull(data.capacity_pct) || !integerOrNull(data.capacity_ml) ||
      !integerOrNull(data.water_ml)) return false;
  if (Number.isSafeInteger(data.battery_pct) && data.battery_pct > 100) return false;
  if (Number.isSafeInteger(data.capacity_pct) && data.capacity_pct > 100) return false;
  if (data.level_valid !== undefined && typeof data.level_valid !== "boolean") return false;
  return true;
}

function renderHistoryCurrentValues(data) {
  const body = historyTableBodyEl;
  if (!body) return;
  body.innerHTML = "";
  body.textContent = "";
  const table = document.createElement("table");
  const caption = document.createElement("caption");
  caption.textContent = t("history_table_caption");
  table.appendChild(caption);
  const head = document.createElement("thead"), headRow = document.createElement("tr");
  for (const label of [t("history_table_col_parameter"), t("history_table_col_value"),
    t("history_table_col_unit"), t("history_table_col_validity"), t("history_table_col_updated")]) {
    const th = document.createElement("th");
    th.setAttribute("scope", "col");
    th.textContent = label;
    headRow.appendChild(th);
  }
  head.appendChild(headRow);
  table.appendChild(head);
  const valid = data.valid;
  const valueText = (value, known) => !known || value === null || value === undefined ?
    t("history_table_unknown_value") : String(value);
  const rows = [
    /* Legacy model uptime is not qualified unless the projection says so. */
    ["uptime", t("uptime"), data.uptime_s, "s", valid.uptime === true],
    ["battery", t("battery"), data.battery_pct, "%", valid.battery === true],
    ["flow", t("flow"), data.flow_ml_min, "ml/min", valid.flow === true],
    ["capacity_pct", t("tank_fullness"), data.capacity_pct, "%", valid.capacity === true],
    ["capacity_ml", t("history_table_capacity_volume"), data.capacity_ml, "ml", valid.capacity === true],
    ["water_ml", t("history_table_water_volume"), data.water_ml, "ml", valid.capacity === true],
  ];
  const tbody = document.createElement("tbody");
  for (const [id, label, value, unit, known] of rows) {
    const tr = document.createElement("tr");
    tr.setAttribute("data-parameter", id);
    for (const cell of [label, valueText(value, known), unit,
      known ? t("history_table_known") : t("history_table_unknown"),
      t("history_table_unknown_value")]) {
      const td = document.createElement("td");
      td.textContent = String(cell);
      tr.appendChild(td);
    }
    tbody.appendChild(tr);
  }
  table.appendChild(tbody);
  body.appendChild(table);
  if (historyTableStatusEl) historyTableStatusEl.textContent = t("history_table_status_success");
  if (historyTableReceiptEl) historyTableReceiptEl.textContent =
    t("history_table_receipt") + ": " + new Date().toISOString() + " \u00b7 " + t("history_table_source");
  historyCurrentValid = true;
}

async function loadHistoryCurrentValues() {
  cancelHistoryCurrent();
  const token = historyCurrentGeneration, generation = historyLoadGeneration;
  const current = () => token === historyCurrentGeneration &&
    generation === historyLoadGeneration && historyViewMode === "table";
  if (historyTableStatusEl) historyTableStatusEl.textContent = t("history_table_loading");
  try {
    const controller = new AbortController();
    historyCurrentController = controller;
    const data = await ownerHistoryRequest("/telemetry/current", controller.signal);
    if (!current() || controller.signal.aborted) return null;
    if (!validateHistoryCurrent(data)) throw new Error(t("history_table_invalid_evidence"));
    renderHistoryCurrentValues(data);
    return true;
  } catch (e) {
    if (!current()) return null;
    if (historyCurrentValid) {
      if (historyTableStatusEl) historyTableStatusEl.textContent =
        t("history_table_previous_kept") + " " + e.message;
    } else {
      if (historyTableBodyEl) {
        historyTableBodyEl.innerHTML = "";
        historyTableBodyEl.textContent = "";
      }
      if (historyTableReceiptEl) historyTableReceiptEl.textContent = "";
      if (historyTableStatusEl) historyTableStatusEl.textContent =
        t("history_table_unavailable") + ": " + e.message;
    }
    return false;
  } finally {
    if (token === historyCurrentGeneration) historyCurrentController = null;
  }
}

function renderHistoryShell(el) {
  historyRangeSeconds = Object.create(null);
  historyCalendarRanges = new Set();
  if (historyInteractionRoot && historyInteractionHandler && historyInteractionRoot.removeEventListener)
    for (const name of ["click", "input", "change", "submit", "keydown", "pointerdown"])
      historyInteractionRoot.removeEventListener(name, historyInteractionHandler, true);
  historyInteractionRoot = el;
  historyInteractionHandler = () => { ++historyInteractionGeneration; };
  for (const name of ["click", "input", "change", "submit", "keydown", "pointerdown"])
    el.addEventListener(name, historyInteractionHandler, true);
  discardHistoryDownload();
  historyPointers.clear(); historySuppressedPointers.clear(); historyPinchDistance = null;
  historyCanvas = null;
  el.innerHTML = "";
  historyModeGroupEl = null;
  historyModeButtons = Object.create(null);
  historyScaleGroupEl = null;
  historyScaleButtons = Object.create(null);
  historyScaleNoteEl = null;
  historyChartPanelEl = null;
  historyChartFormEl = null;
  historyRangeFieldEl = historyStartFieldEl = historyEndFieldEl = null;
  historyChartFields = null;
  historyNowBarEl = historyNowLiveEl = historyNowWindowEl = null;
  historyNowResumeEl = historyNowNoteEl = null;
  historyTablePanelEl = historyTableBodyEl = historyTableStatusEl = null;
  historyTableReceiptEl = null;
  historyDownloadPanelEl = historyDownloadCsvEl = historyDownloadJsonEl = null;
  historyDownloadStatusEl = historyDownloadLinkEl = null;
  historyViewState = null; historyViewControlsEl = null;
  historyZoomInEl = historyZoomOutEl = null;
  historyPanLeftEl = historyPanRightEl = historyResetEl = null;
  historyViewStatusEl = historyCursorEl = null;
  historyCursorSlot = null; historyDrag = null;
  historySeriesModeGroupEl = null;
  historySeriesModeButtons = Object.create(null);
  historySeriesFieldsEl = historySeriesRowsEl = null;
  historySeriesLoadEl = historySeriesMoreEl = historySeriesStatusEl = null;
  historySeriesAddEl = null;
  historySeriesState = null;
  historyMultiValid = false;
  historySeriesMode = "single";
  historyHistorySeriesMode = "single";
  historyCommittedHidden = true; historyCommittedStatus = ""; historyCommittedScale = null;
  historySeriesPairs = [{ device: "", sensor: "" }];
  historyTelemetryQuery = null;
  historyCurrentValid = false;

  /* Watering journal panel (channel=watering). */
  const journalPanel = document.createElement("div");
  journalPanel.className = "panel";
  const journalTitle = document.createElement("h3");
  journalTitle.textContent = t("history_journal");
  journalPanel.appendChild(journalTitle);
  const journalBody = document.createElement("div");
  journalPanel.appendChild(journalBody);
  el.appendChild(journalPanel);
  historyJournalEl = journalBody;

  /* View-control toolbar: mode, then History-only scales. */
  const viewPanel = document.createElement("div");
  viewPanel.className = "panel";
  viewPanel.id = "history-view-toolbar-panel";
  const toolbar = document.createElement("div");
  toolbar.className = "inline-form view-toolbar";
  toolbar.id = "history-view-toolbar";

  const modeGroup = document.createElement("div");
  modeGroup.className = "mode-group";
  modeGroup.id = "history-mode-group";
  modeGroup.setAttribute("role", "radiogroup");
  modeGroup.setAttribute("aria-label", t("history_mode_group"));
  historyModeGroupEl = modeGroup;
  for (const mode of HISTORY_VIEW_MODES) {
    const button = document.createElement("button");
    button.type = "button";
    button.id = "history-mode-" + mode;
    button.setAttribute("role", "radio");
    button.textContent = t("history_mode_" + mode);
    button.setAttribute("aria-label", t("history_mode_" + mode));
    button.addEventListener("click", () => { setHistoryMode(mode); });
    button.addEventListener("keydown", (ev) => {
      if (!ev || ["ArrowLeft", "ArrowRight", "ArrowUp", "ArrowDown", "Home", "End"].indexOf(ev.key) < 0)
        return;
      ev.preventDefault();
      const index = HISTORY_VIEW_MODES.indexOf(mode);
      let next = index;
      if (ev.key === "ArrowRight" || ev.key === "ArrowDown")
        next = (index + 1) % HISTORY_VIEW_MODES.length;
      else if (ev.key === "ArrowLeft" || ev.key === "ArrowUp")
        next = (index + HISTORY_VIEW_MODES.length - 1) % HISTORY_VIEW_MODES.length;
      else if (ev.key === "Home") next = 0;
      else if (ev.key === "End") next = HISTORY_VIEW_MODES.length - 1;
      setHistoryMode(HISTORY_VIEW_MODES[next], true);
    });
    historyModeButtons[mode] = button;
    modeGroup.appendChild(button);
  }
  toolbar.appendChild(modeGroup);

  const scaleGroup = document.createElement("div");
  scaleGroup.className = "scale-group";
  scaleGroup.id = "history-scale-group";
  scaleGroup.setAttribute("role", "group");
  scaleGroup.setAttribute("aria-label", t("history_scale_group"));
  historyScaleGroupEl = scaleGroup;
  for (const scale of HISTORY_SCALES) {
    const button = document.createElement("button");
    button.type = "button";
    button.id = "history-scale-" + scale.key;
    button.textContent = t(scale.label);
    button.addEventListener("click", () => { selectHistoryScale(scale); });
    historyScaleButtons[scale.key] = button;
    scaleGroup.appendChild(button);
  }
  toolbar.appendChild(scaleGroup);
  viewPanel.appendChild(toolbar);

  const scaleNote = document.createElement("p");
  scaleNote.className = "note";
  scaleNote.id = "history-scale-note";
  scaleNote.textContent = t("history_scale_unsupported_note");
  viewPanel.appendChild(scaleNote);
  historyScaleNoteEl = scaleNote;
  el.appendChild(viewPanel);

  /* Chart panel. */
  const chartPanel = document.createElement("div");
  chartPanel.className = "panel";
  chartPanel.id = "history-view-chart-panel";
  historyChartPanelEl = chartPanel;
  const chartTitle = document.createElement("h3");
  chartTitle.textContent = t("history_chart");
  chartPanel.appendChild(chartTitle);

  const form = document.createElement("form");
  form.className = "inline-form";
  historyChartFormEl = form;
  const range = historyRangeField();
  const start = historyNumberField("start", t("history_start"), "0");
  const end = historyNumberField("end", t("history_end"), "3600");
  const bucket = historyNumberField("bucket", t("history_bucket"), "300");
  const device = historyTextField("device", t("sensor_device"), "");
  const sensor = historyTextField("sensor", t("sensor_series"), "");
  const loadBtn = document.createElement("button");
  loadBtn.type = "submit";
  loadBtn.textContent = t("history_load");
  for (const field of [range, start, end, bucket, device, sensor, loadBtn]) form.appendChild(field);
  chartPanel.appendChild(form);
  const draftNote = document.createElement("p");
  draftNote.className = "note";
  draftNote.textContent = t("history_telemetry_query_draft");
  chartPanel.appendChild(draftNote);
  range.id = "history-range-field";
  start.id = "history-start-field";
  end.id = "history-end-field";
  historyRangeFieldEl = range;
  historyStartFieldEl = start;
  historyEndFieldEl = end;
  historyChartFields = { range, start, end, bucket, device, sensor, loadBtn };

  const seriesToolbar = document.createElement("div");
  seriesToolbar.className = "inline-form";
  const seriesModeGroup = document.createElement("div");
  seriesModeGroup.className = "mode-group";
  seriesModeGroup.id = "history-series-mode-group";
  seriesModeGroup.setAttribute("role", "radiogroup");
  seriesModeGroup.setAttribute("aria-label", t("history_series_mode_group"));
  historySeriesModeGroupEl = seriesModeGroup;
  for (const mode of HISTORY_SERIES_MODES) {
    const button = document.createElement("button");
    button.type = "button";
    button.id = "history-series-mode-" + mode;
    button.setAttribute("role", "radio");
    button.textContent = t("history_series_mode_" + mode);
    button.setAttribute("aria-label", t("history_series_mode_" + mode));
    button.addEventListener("click", () => { setHistorySeriesMode(mode); });
    historySeriesModeButtons[mode] = button;
    seriesModeGroup.appendChild(button);
  }
  seriesToolbar.appendChild(seriesModeGroup);
  chartPanel.appendChild(seriesToolbar);

  const seriesFields = document.createElement("div");
  seriesFields.id = "history-series-fields";
  seriesFields.hidden = true;
  const seriesNote = document.createElement("p");
  seriesNote.className = "note";
  seriesNote.textContent = t("history_series_note");
  seriesFields.appendChild(seriesNote);
  const seriesRows = document.createElement("div");
  seriesRows.id = "history-series-rows";
  seriesFields.appendChild(seriesRows);
  const seriesAdd = document.createElement("button");
  seriesAdd.type = "button";
  seriesAdd.id = "history-series-add";
  seriesAdd.textContent = t("history_series_add");
  seriesAdd.addEventListener("click", () => { historySeriesAddRow(); });
  const seriesLoad = document.createElement("button");
  seriesLoad.type = "button";
  seriesLoad.id = "history-series-load";
  seriesLoad.textContent = t("history_series_load");
  seriesLoad.addEventListener("click", () => {
    const f = historyChartFields;
    return loadMultiChart(f.range.select.value ? null : Number(f.start.input.value),
      Number(f.end.input.value), Number(f.bucket.input.value), undefined, f.range.select.value);
  });
  const seriesMore = document.createElement("button");
  seriesMore.type = "button";
  seriesMore.id = "history-series-more";
  seriesMore.textContent = t("history_series_more");
  seriesMore.hidden = true;
  seriesMore.disabled = true;
  seriesMore.addEventListener("click", () => { loadHistorySeriesMore(); });
  seriesFields.appendChild(seriesAdd);
  seriesFields.appendChild(seriesLoad);
  seriesFields.appendChild(seriesMore);
  const seriesStatus = document.createElement("p");
  seriesStatus.id = "history-series-status";
  seriesStatus.className = "note";
  seriesStatus.setAttribute("role", "status");
  seriesStatus.setAttribute("aria-live", "polite");
  seriesFields.appendChild(seriesStatus);
  chartPanel.appendChild(seriesFields);
  historySeriesFieldsEl = seriesFields;
  historySeriesRowsEl = seriesRows;
  historySeriesAddEl = seriesAdd;
  historySeriesLoadEl = seriesLoad;
  historySeriesMoreEl = seriesMore;
  historySeriesStatusEl = seriesStatus;
  renderHistorySeriesRows();

  const rangeNote = document.createElement("p");
  rangeNote.className = "note";
  rangeNote.textContent = t("history_telemetry_range_loading");
  chartPanel.appendChild(rangeNote);
  historyRangeNoteEl = rangeNote;
  range.select.addEventListener("change", () => syncHistoryRangeFields());

  const nowBar = document.createElement("div");
  nowBar.className = "now-bar";
  nowBar.id = "history-now-bar";
  nowBar.hidden = true;
  historyNowBarEl = nowBar;
  const nowWindow = document.createElement("p");
  nowWindow.id = "history-now-window";
  nowWindow.className = "note";
  nowWindow.setAttribute("role", "status");
  nowWindow.textContent = t("history_now_window_unknown");
  historyNowWindowEl = nowWindow;
  const nowLive = document.createElement("span");
  nowLive.id = "history-now-live";
  nowLive.className = "live-indicator live";
  nowLive.setAttribute("role", "status");
  nowLive.setAttribute("aria-live", "polite");
  historyNowLiveEl = nowLive;
  const nowResume = document.createElement("button");
  nowResume.type = "button";
  nowResume.id = "history-now-resume";
  nowResume.textContent = t("history_now_resume");
  nowResume.hidden = true;
  nowResume.addEventListener("click", () => { resumeHistoryNow(); });
  historyNowResumeEl = nowResume;
  const nowNote = document.createElement("p");
  nowNote.id = "history-now-note";
  nowNote.className = "note";
  historyNowNoteEl = nowNote;
  nowBar.appendChild(nowWindow);
  nowBar.appendChild(nowLive);
  nowBar.appendChild(nowResume);
  nowBar.appendChild(nowNote);
  chartPanel.appendChild(nowBar);

  const canvas = document.createElement("canvas");
  canvas.className = "chart-canvas";
  canvas.setAttribute("role", "img");
  canvas.setAttribute("aria-label", t("history_chart"));
  canvas.setAttribute("aria-describedby", "history-chart-status");
  chartPanel.appendChild(canvas);
  historyChartStatus = document.createElement("p");
  historyChartStatus.id = "history-chart-status";
  historyChartStatus.setAttribute("role", "status");
  chartPanel.appendChild(historyChartStatus);

  const viewControls = document.createElement("div");
  viewControls.className = "inline-form chart-view-controls";
  viewControls.id = "history-chart-view-controls";
  viewControls.setAttribute("role", "group");
  viewControls.setAttribute("aria-label", t("history_view_group"));
  historyViewControlsEl = viewControls;
  const viewButton = (id, key, action) => {
    const button = document.createElement("button");
    button.type = "button";
    button.id = id;
    button.textContent = t(key);
    button.setAttribute("aria-label", t(key));
    button.addEventListener("click", () => {
      if (canvas !== historyCanvas) return;
      pauseHistoryNow();
      action();
    });
    viewControls.appendChild(button);
    return button;
  };
  historyZoomInEl = viewButton("history-zoom-in", "history_zoom_in", () => historyZoomView(0.5));
  historyZoomOutEl = viewButton("history-zoom-out", "history_zoom_out", () => historyZoomView(2));
  historyPanLeftEl = viewButton("history-pan-left", "history_pan_left", () => historyPanView(-1));
  historyPanRightEl = viewButton("history-pan-right", "history_pan_right", () => historyPanView(1));
  historyResetEl = viewButton("history-reset", "history_reset", () => historyResetView());
  historyViewStatusEl = document.createElement("p");
  historyViewStatusEl.id = "history-view-status";
  historyViewStatusEl.className = "note";
  historyViewStatusEl.setAttribute("role", "status");
  historyViewStatusEl.textContent = t("history_view_window_empty");
  viewControls.appendChild(historyViewStatusEl);
  chartPanel.appendChild(viewControls);

  historyCursorEl = document.createElement("p");
  historyCursorEl.id = "history-chart-cursor";
  historyCursorEl.className = "note chart-cursor";
  historyCursorEl.setAttribute("role", "status");
  historyCursorEl.setAttribute("aria-live", "polite");
  historyCursorEl.hidden = true;
  historyCursorEl.textContent = "";
  chartPanel.appendChild(historyCursorEl);

  const downloadPanel = document.createElement("div");
  downloadPanel.className = "inline-form";
  downloadPanel.id = "history-telemetry-download";
  const csvButton = document.createElement("button");
  csvButton.type = "button";
  csvButton.id = "history-download-csv";
  csvButton.textContent = t("history_download_csv");
  csvButton.setAttribute("aria-label", t("history_download_csv"));
  csvButton.disabled = true;
  const jsonButton = document.createElement("button");
  jsonButton.type = "button";
  jsonButton.id = "history-download-json";
  jsonButton.textContent = t("history_download_json");
  jsonButton.setAttribute("aria-label", t("history_download_json"));
  jsonButton.disabled = true;
  const downloadStatus = document.createElement("p");
  downloadStatus.id = "history-download-status";
  downloadStatus.className = "note";
  downloadStatus.setAttribute("role", "status");
  downloadStatus.setAttribute("aria-live", "polite");
  downloadStatus.textContent = t("history_download_waiting");
  const downloadLink = document.createElement("a");
  downloadLink.id = "history-download-link";
  downloadLink.className = "export-link";
  downloadLink.hidden = true;
  downloadLink.rel = "noopener";
  historyDownloadPanelEl = downloadPanel;
  historyDownloadCsvEl = csvButton;
  historyDownloadJsonEl = jsonButton;
  historyDownloadStatusEl = downloadStatus;
  historyDownloadLinkEl = downloadLink;
  downloadPanel.appendChild(csvButton);
  downloadPanel.appendChild(jsonButton);
  downloadPanel.appendChild(downloadStatus);
  downloadPanel.appendChild(downloadLink);
  chartPanel.appendChild(downloadPanel);

  historyTelemetryMetaEl = document.createElement("div");
  historyTelemetryMetaEl.id = "history-telemetry-metadata";
  chartPanel.appendChild(historyTelemetryMetaEl);
  historyBucketEl = document.createElement("div");
  historyBucketEl.className = "scroll";
  chartPanel.appendChild(historyBucketEl);
  el.appendChild(chartPanel);
  historyCanvas = canvas;
  canvas.tabIndex = 0;
  canvas.addEventListener("pointerdown", (ev) => { if (canvas === historyCanvas) historyPointerDown(ev); });
  canvas.addEventListener("pointermove", (ev) => { if (canvas === historyCanvas) historyPointerMove(ev); });
  canvas.addEventListener("pointerup", (ev) => { if (canvas === historyCanvas) historyPointerUp(ev); });
  canvas.addEventListener("pointercancel", (ev) => {
    if (canvas !== historyCanvas) return;
    if (Number.isInteger(ev.pointerId)) {
      if (historySuppressedPointers.delete(ev.pointerId)) return;
      if (!historyPointers.has(ev.pointerId)) return;
    }
    historyCancelGesture();
    if (Number.isInteger(ev.pointerId)) historySuppressedPointers.delete(ev.pointerId);
    historyClearCursor(true);
  });
  canvas.addEventListener("pointerleave", (ev) => {
    if (canvas !== historyCanvas) return;
    if (ev && Number.isInteger(ev.pointerId) &&
        (historySuppressedPointers.has(ev.pointerId) ||
         (historyPointers.size > 0 && !historyPointers.has(ev.pointerId)))) return;
    historyCancelGesture();
    historyClearCursor(true);
  });
  canvas.addEventListener("wheel", (ev) => { if (canvas === historyCanvas) { pauseHistoryNow(); historyWheelView(ev); } });
  canvas.addEventListener("keydown", (ev) => { if (canvas === historyCanvas) { pauseHistoryNow(); historyChartKeyDown(ev); } });
  for (const name of ["pointerdown", "click", "keydown"])
    historyBucketEl.addEventListener(name, () => pauseHistoryNow());

  csvButton.addEventListener("click", () => startTelemetryDownload("csv"));
  jsonButton.addEventListener("click", () => startTelemetryDownload("json"));

  form.addEventListener("submit", (ev) => {
    ev.preventDefault();
    if (historyViewMode === "now") return refreshHistoryNow();
    if (historyViewMode === "table") return loadHistoryCurrentValues();
    return historySubmitChart(range.select.value ? null : Number(start.input.value),
      Number(end.input.value),
      Number(bucket.input.value),
      range.select.value);
  });

  /* Current-values table panel (Table mode only). */
  const tablePanel = document.createElement("div");
  tablePanel.className = "panel";
  tablePanel.id = "history-table-panel";
  tablePanel.hidden = true;
  historyTablePanelEl = tablePanel;
  const tableTitle = document.createElement("h3");
  tableTitle.textContent = t("history_table_title");
  tablePanel.appendChild(tableTitle);
  const tableNote = document.createElement("p");
  tableNote.className = "note";
  tableNote.textContent = t("history_table_note");
  tablePanel.appendChild(tableNote);
  const tableStatus = document.createElement("p");
  tableStatus.id = "history-table-status";
  tableStatus.setAttribute("role", "status");
  historyTableStatusEl = tableStatus;
  const tableReceipt = document.createElement("p");
  tableReceipt.id = "history-table-receipt";
  tableReceipt.className = "note";
  historyTableReceiptEl = tableReceipt;
  const tableRefresh = document.createElement("button");
  tableRefresh.type = "button";
  tableRefresh.id = "history-table-refresh";
  tableRefresh.textContent = t("history_table_refresh");
  tableRefresh.addEventListener("click", () => { loadHistoryCurrentValues(); });
  const tableBody = document.createElement("div");
  tableBody.className = "scroll";
  tableBody.id = "history-table-body";
  historyTableBodyEl = tableBody;
  tablePanel.appendChild(tableStatus);
  tablePanel.appendChild(tableReceipt);
  tablePanel.appendChild(tableRefresh);
  tablePanel.appendChild(tableBody);
  el.appendChild(tablePanel);

  /* Water usage panel. */
  const usagePanel = document.createElement("div");
  usagePanel.className = "panel";
  const usageTitle = document.createElement("h3");
  usageTitle.textContent = t("history_usage");
  usagePanel.appendChild(usageTitle);
  const usageForm = document.createElement("form"); usageForm.className = "inline-form";
  const usageStart = historyNumberField("usage-start", t("history_usage_start"), "");
  const usageEnd = historyNumberField("usage-end", t("history_usage_end"), "");
  const usageApply = document.createElement("button"); usageApply.type = "submit";
  usageApply.textContent = t("history_usage_apply");
  const usageReset = document.createElement("button"); usageReset.type = "button";
  usageReset.textContent = t("history_usage_reset");
  for (const field of [usageStart, usageEnd, usageApply, usageReset]) usageForm.appendChild(field);
  usagePanel.appendChild(usageForm);
  const usageBody = document.createElement("div");
  usagePanel.appendChild(usageBody);
  el.appendChild(usagePanel);
  historyUsageEl = usageBody;
  usageForm.addEventListener("submit", ev => {
    ev.preventDefault(); return loadUsage(usageStart.input.value, usageEnd.input.value);
  });
  usageReset.addEventListener("click", () => {
    usageStart.input.value = usageEnd.input.value = ""; return loadUsage();
  });

  appendCanonicalUsagePanel(el);

  /* Log panel. */
  const logPanel = document.createElement("div");
  logPanel.className = "panel";
  const logHead = document.createElement("div");
  logHead.className = "card-head";
  const logTitle = document.createElement("h3");
  logTitle.textContent = t("history_logs");
  logHead.appendChild(logTitle);

  const channelSel = document.createElement("select");
  channelSel.setAttribute("aria-label", t("history_channel"));
  for (const c of ["any", "telemetry", "event", "checkrun", "watering"]) {
    const opt = document.createElement("option");
    opt.value = c;
    opt.textContent = c;
    channelSel.appendChild(opt);
  }
  channelSel.value = historyChannel;
  channelSel.addEventListener("change", () => {
    historyChannel = channelSel.value;
    historyLogs = [];
    loadHistoryLogs(null);
  });
  logHead.appendChild(channelSel);

  logHead.appendChild(exportLink("csv", t("history_export_csv")));
  logHead.appendChild(exportLink("json", t("history_export_json")));
  logPanel.appendChild(logHead);

  const logList = document.createElement("div");
  logPanel.appendChild(logList);
  el.appendChild(logPanel);
  historyLogEl = logList;

  updateHistoryModeControls(false);
  updateHistoryScaleControls();
  updateHistorySeriesModeControls(false);
  updateHistoryViewVisibility();
  updateHistoryNowIndicator();
  updateHistoryDownloadControls();
  updateHistoryViewControls();
  installHistoryVisibility();
  const priorStop = stopHistory;
  stopHistory = () => {
    priorStop();
    removeHistoryVisibility();
    ++historyNowCycle;
    stopHistoryNowTimer();
    cancelHistoryCurrent();
    cancelHistoryCanonicalUsage();
    discardHistoryDownload();
  };
}

const TELEMETRY_OUTCOME_KEYS = {
  unsupported_range: "history_telemetry_outcome_unsupported_range",
  range_conflict: "history_telemetry_outcome_range_conflict",
  clock_unavailable: "history_telemetry_outcome_clock_unavailable",
  device_sensor_pair_required: "history_telemetry_outcome_device_sensor_pair_required",
  telemetry_source_unsupported: "history_telemetry_outcome_telemetry_source_unsupported",
  series_invalid: "history_telemetry_outcome_series_invalid",
  series_duplicate: "history_telemetry_outcome_series_duplicate",
  series_too_many: "history_telemetry_outcome_series_too_many",
  series_parameter_required: "history_telemetry_outcome_series_parameter_required",
};

function telemetryOutcomeError(code, message) {
  const error = new Error(message);
  error.telemetryOutcome = code;
  return error;
}

function telemetryOutcomeCode(error) {
  const code = error && (error.telemetryOutcome || (error.body && error.body.error));
  return typeof code === "string" &&
    Object.prototype.hasOwnProperty.call(TELEMETRY_OUTCOME_KEYS, code) ? code : null;
}

function telemetryUint(value) {
  return Number.isSafeInteger(value) && value >= 0;
}

function telemetryInt(value) {
  return Number.isSafeInteger(value);
}

function telemetryText(value) {
  return value === null || value === undefined || value === "" ? t("history_owner_unknown") : String(value);
}

function historyRangeTokenSeconds(token) {
  if (typeof token !== "string") return null;
  if (Object.prototype.hasOwnProperty.call(historyRangeSeconds, token)) return historyRangeSeconds[token];
  const match = /^rolling_([1-9][0-9]*)s$/.exec(token);
  if (!match) return null;
  const seconds = Number(match[1]);
  return Number.isSafeInteger(seconds) && seconds > 0 ? seconds : null;
}

function telemetryQualityLabel(quality) {
  return typeof quality === "string" && ["measured", "partial", "gap_only", "empty"].includes(quality) ?
    t("history_telemetry_quality_" + quality) : t("history_telemetry_unknown_quality");
}

async function loadTelemetryCatalog() {
  const select = historyRangeEl, note = historyRangeNoteEl;
  if (!select) return;
  const generation = historyLoadGeneration, chartGeneration = historyChartGeneration;
  const interactionGeneration = historyInteractionGeneration;
  const current = () => generation === historyLoadGeneration && select === historyRangeEl;
  const untouched = () => chartGeneration === historyChartGeneration &&
    interactionGeneration === historyInteractionGeneration;
  try {
    const data = await ownerHistoryRequest("/telemetry/catalog");
    if (!current()) return;
    if (!data || data.schema !== 1 || !Array.isArray(data.ranges))
      throw new Error(t("history_error_catalog"));
    const declared = [], seen = new Set(), calendars = new Set();
    for (const range of data.ranges) {
      if (!range || range.supported !== true || typeof range.id !== "string" ||
          seen.has(range.id)) continue;
      if (range.kind === "rolling") {
        if (!/^rolling_[1-9][0-9]*s$/.test(range.id)) continue;
        if (!Number.isSafeInteger(range.seconds) || range.seconds <= 0) continue;
        seen.add(range.id);
        declared.push({ id: range.id, seconds: range.seconds });
      } else if (range.kind === "calendar") {
        if (!/^calendar_[a-z]+$/.test(range.id)) continue;
        if (range.requires !== "valid_controller_clock") continue;
        seen.add(range.id);
        calendars.add(range.id);
      }
    }
    const previous = select.value;
    select.innerHTML = "";
    const custom = document.createElement("option");
    custom.value = ""; custom.textContent = t("history_telemetry_range_custom");
    select.appendChild(custom);
    historyRangeSeconds = Object.create(null);
    historyCalendarRanges = calendars;
    for (const range of declared) {
      historyRangeSeconds[range.id] = range.seconds;
      const option = document.createElement("option");
      option.value = range.id;
      option.textContent = range.id + " (" + range.seconds + " s)";
      select.appendChild(option);
    }
    for (const id of calendars) {
      const option = document.createElement("option");
      option.value = id;
      option.textContent = id + " (" + t("history_telemetry_range_calendar_suffix") + ")";
      select.appendChild(option);
    }
    select.value = declared.some(range => range.id === previous) ||
      calendars.has(previous) ? previous : "";
    const priorScale = historyScaleForToken(historyScaleToken);
    let resolved = priorScale ? historyScaleResolvedToken(priorScale) : null;
    if (resolved === null) {
      for (const key of ["day", "hour", "week", "month", "year"]) {
        resolved = historyScaleResolvedToken(HISTORY_SCALES.find(scale => scale.key === key));
        if (resolved !== null) break;
      }
    }
    if (untouched()) historyScaleToken = resolved;
    updateHistoryScaleControls();
    if (note) note.textContent = declared.length || calendars.size ?
      calendars.size ? t("history_telemetry_range_calendar_hint") :
        t("history_telemetry_range_hint") : t("history_telemetry_range_unavailable");
  } catch (e) {
    if (!current()) return;
    historyRangeSeconds = Object.create(null);
    historyCalendarRanges = new Set();
    if (untouched()) historyScaleToken = null;
    updateHistoryScaleControls();
    if (note) note.textContent = t("history_telemetry_range_catalog_failed");
  }
}

function validateTelemetryEvidence(data, expected, options = {}) {
  const fail = () => { throw new Error(t("history_telemetry_invalid_evidence")); };
  const capacity = expected.device ? 64 : 16;
  const offset = options.offset === undefined ? 0 : options.offset;
  if (!data || typeof data !== "object" || data.bucket_sec !== expected.bucket) fail();
  const range = data.range;
  if (!range || range.basis !== "utc_epoch_s" || range.start_inclusive !== true ||
      range.end_exclusive !== true || !telemetryInt(range.start) || !telemetryInt(range.end)) fail();
  let start, end;
  if (expected.calendar) {
    if (range.anchor !== "controller_local_fixed_offset" || range.kind !== "calendar" ||
        range.range !== expected.token ||
        range.time_basis !== "controller_local_fixed_offset_not_utc" ||
        !telemetryInt(range.utc_offset_min) || !telemetryInt(range.local_start) ||
        !telemetryInt(range.local_end) ||
        range.local_start + range.utc_offset_min * 60 !== range.start ||
        range.local_end + range.utc_offset_min * 60 !== range.end ||
        range.start > range.end) fail();
    start = range.start;
    end = range.end;
  } else {
    if (range.anchor !== (expected.rolling ? "rolling_end" : "caller_supplied") ||
        range.start !== expected.start || range.end !== expected.end ||
        range.kind !== undefined || range.range !== undefined || range.time_basis !== undefined ||
        range.local_start !== undefined || range.local_end !== undefined ||
        range.utc_offset_min !== undefined) fail();
    start = expected.start;
    end = expected.end;
  }
  const bounds = data.bucket_bounds, total = Math.ceil((end - start) / expected.bucket);
  if (!telemetryUint(offset) || offset > total) fail();
  const continued = offset > 0;
  const remaining = total - offset;
  const truncated = remaining > capacity;
  if (!bounds || !telemetryUint(bounds.total) || !telemetryUint(bounds.returned) ||
      typeof bounds.truncated !== "boolean" || bounds.total !== total ||
      bounds.truncated !== truncated) fail();
  if (continued) {
    if (!telemetryUint(bounds.offset) || bounds.offset !== offset ||
        bounds.next_offset !== (truncated ? offset + capacity : null)) fail();
  } else if (bounds.offset !== undefined || bounds.next_offset !== undefined) fail();
  if (!Array.isArray(data.buckets) || data.buckets.length > capacity ||
      bounds.returned !== data.buckets.length) fail();
  const pageStart = start + offset * expected.bucket;
  if (!telemetryInt(pageStart) || pageStart > end) fail();
  let previous = null;
  for (const b of data.buckets) {
    if (!b || !telemetryInt(b.t) || b.t < pageStart || b.t >= end ||
        (b.t - start) % expected.bucket !== 0 || (previous !== null && b.t <= previous) ||
        !telemetryUint(b.count) || !telemetryUint(b.gaps) ||
        (b.quality !== undefined && typeof b.quality !== "string")) fail();
    if (b.count > 0 && (!telemetryInt(b.min) || !telemetryInt(b.max) || !telemetryInt(b.mean) ||
        b.min > b.mean || b.mean > b.max)) fail();
    previous = b.t;
  }
  const coverage = data.coverage;
  if (!coverage || coverage.complete !== false || typeof coverage.qualification !== "string") fail();
  if (coverage.source === "hot") {
    if (!["retained", "capacity", "matching", "evicted", "gaps", "unknown_time", "invalid_samples",
      "unreadable_slots", "empty_slots"].every(key => telemetryUint(coverage[key])) ||
        typeof coverage.wrapped !== "boolean" || typeof coverage.ring_exhausted !== "boolean" ||
        coverage.retained > coverage.capacity) fail();
  } else if (coverage.source === "rolling_sensor_ring") {
    const counters = telemetryUint(coverage.retained) && telemetryUint(coverage.capacity) &&
      coverage.capacity > 0 && coverage.retained <= coverage.capacity &&
      typeof coverage.ring_exhausted === "boolean";
    const unsupported = coverage.retained === null && coverage.capacity === null &&
      coverage.ring_exhausted === "unknown" &&
      coverage.retention_metadata === "unsupported_sensor_source_exposes_no_counters";
    if (!counters && !unsupported) fail();
    if (counters && (typeof coverage.retention_metadata !== "string" ||
        coverage.retention_metadata === "unsupported_sensor_source_exposes_no_counters")) fail();
  } else fail();
  const series = data.series;
  if (!series || typeof series.quantity !== "string" || typeof series.conversion !== "string" ||
      typeof series.calibration !== "string") fail();
  if (expected.device) {
    if (series.kind !== "device_sensor" || series.device !== expected.device ||
        series.parameter !== expected.sensor || data.device !== expected.device ||
        data.sensor !== expected.sensor) fail();
  } else if (series.kind !== "history_channel" || series.quantity !== "unclassified_scalar" ||
      series.canonical_unit !== null || data.device !== undefined || data.sensor !== undefined) fail();
  if (data.uncertain !== undefined && !telemetryUint(data.uncertain)) fail();
}

function telemetrySharedRange(data, expected, fail) {
  const range = data && data.range;
  if (!range || range.basis !== "utc_epoch_s" || range.start_inclusive !== true ||
      range.end_exclusive !== true || !telemetryInt(range.start) || !telemetryInt(range.end)) fail();
  if (expected.calendar) {
    if (range.anchor !== "controller_local_fixed_offset" || range.kind !== "calendar" ||
        range.range !== expected.token ||
        range.time_basis !== "controller_local_fixed_offset_not_utc" ||
        !telemetryInt(range.utc_offset_min) || !telemetryInt(range.local_start) ||
        !telemetryInt(range.local_end) ||
        range.local_start + range.utc_offset_min * 60 !== range.start ||
        range.local_end + range.utc_offset_min * 60 !== range.end ||
        range.start > range.end) fail();
    return { start: range.start, end: range.end };
  }
  if (range.anchor !== (expected.rolling ? "rolling_end" : "caller_supplied") ||
      range.start !== expected.start || range.end !== expected.end ||
      range.kind !== undefined || range.range !== undefined || range.time_basis !== undefined ||
      range.local_start !== undefined || range.local_end !== undefined ||
      range.utc_offset_min !== undefined) fail();
  return { start: expected.start, end: expected.end };
}

function telemetrySharedBounds(data, bucketSec, start, end, offset, capacity, fail) {
  const bounds = data.bucket_bounds, total = Math.ceil((end - start) / bucketSec);
  if (!telemetryUint(offset) || offset > total) fail();
  const truncated = total - offset > capacity;
  if (!bounds || !telemetryUint(bounds.total) || !telemetryUint(bounds.returned) ||
      typeof bounds.truncated !== "boolean" || bounds.total !== total ||
      bounds.truncated !== truncated) fail();
  if (offset > 0) {
    if (!telemetryUint(bounds.offset) || bounds.offset !== offset ||
        bounds.next_offset !== (truncated ? offset + capacity : null)) fail();
  } else if (bounds.offset !== undefined || bounds.next_offset !== undefined) fail();
  return { total, truncated };
}

function telemetrySensorCoverageValid(coverage) {
  if (!coverage || coverage.complete !== false || typeof coverage.qualification !== "string" ||
      coverage.source !== "rolling_sensor_ring") return false;
  const counters = telemetryUint(coverage.retained) && telemetryUint(coverage.capacity) &&
    coverage.capacity > 0 && coverage.retained <= coverage.capacity &&
    typeof coverage.ring_exhausted === "boolean";
  const unsupported = coverage.retained === null && coverage.capacity === null &&
    coverage.ring_exhausted === "unknown" &&
    coverage.retention_metadata === "unsupported_sensor_source_exposes_no_counters";
  if (!counters && !unsupported) return false;
  if (counters && (typeof coverage.retention_metadata !== "string" ||
      coverage.retention_metadata === "unsupported_sensor_source_exposes_no_counters")) return false;
  return true;
}

function validateTelemetrySeriesEvidence(data, expected, options = {}) {
  const fail = () => { throw new Error(t("history_telemetry_multi_invalid_evidence")); };
  if (!data || typeof data !== "object" || Array.isArray(data)) fail();
  if (data.bucket_sec !== expected.bucket || data.complete !== false) fail();
  const range = telemetrySharedRange(data, expected, fail);
  if (data.time_basis !== (expected.calendar ?
    "controller_local_fixed_offset_not_utc" : "utc_epoch_s")) fail();
  const offset = options.offset === undefined ? 0 : options.offset;
  const window = telemetrySharedBounds(data, expected.bucket, range.start, range.end,
    offset, HISTORY_SERIES_PAGE_CAPACITY, fail);
  if (!Array.isArray(data.series) || data.series.length < 1 ||
      data.series.length > HISTORY_SERIES_MAX ||
      data.series.length !== expected.pairs.length) fail();
  const pageStart = range.start + offset * expected.bucket;
  const seen = new Set();
  let aligned = null;
  for (let i = 0; i < data.series.length; i++) {
    const entry = data.series[i], pair = expected.pairs[i];
    if (!entry || typeof entry !== "object" || Array.isArray(entry)) fail();
    if (typeof entry.device !== "string" || typeof entry.sensor !== "string" ||
        entry.device !== pair.device || entry.sensor !== pair.sensor) fail();
    if (entry.parameter !== null && typeof entry.parameter !== "string") fail();
    if (entry.unit !== null && typeof entry.unit !== "string") fail();
    const identity = pair.device + ":" + pair.sensor;
    if (seen.has(identity)) fail();
    seen.add(identity);
    if (!telemetrySensorCoverageValid(entry.coverage)) fail();
    if (!Array.isArray(entry.buckets) ||
        entry.buckets.length !== data.bucket_bounds.returned ||
        entry.buckets.length > HISTORY_SERIES_PAGE_CAPACITY) fail();
    const slots = [];
    for (const b of entry.buckets) {
      if (!b || !telemetryInt(b.t) || b.t !== pageStart + slots.length * expected.bucket ||
          !telemetryUint(b.count) || !telemetryUint(b.gaps) ||
          (b.quality !== undefined && typeof b.quality !== "string")) fail();
      if (b.count > 0 && (!telemetryInt(b.min) || !telemetryInt(b.max) || !telemetryInt(b.mean) ||
          b.min > b.mean || b.mean > b.max)) fail();
      if (slots.length && b.t <= slots[slots.length - 1]) fail();
      slots.push(b.t);
    }
    if (aligned === null) aligned = slots;
    else if (slots.length !== aligned.length || slots.some((value, index) => value !== aligned[index])) fail();
  }
  return { start: range.start, end: range.end, offset, total: window.total,
    truncated: window.truncated, returned: data.bucket_bounds.returned, pageStart };
}

function historySeriesDecimal(text) {
  return typeof text === "string" && /^[1-9][0-9]*$/.test(text) &&
    (text.length < 20 || (text.length === 20 && text <= "18446744073709551615"));
}

function historySeriesReadPairs() {
  const rows = historySeriesRowsEl && historySeriesRowsEl.children.length ?
    Array.from(historySeriesRowsEl.children, row => ({
      device: row.fields && row.fields.device ? row.fields.device.input.value : "",
      sensor: row.fields && row.fields.sensor ? row.fields.sensor.input.value : "" })) :
    historySeriesPairs;
  if (!Array.isArray(rows) || rows.length < 1)
    throw telemetryOutcomeError("series_invalid", t("history_telemetry_outcome_series_invalid"));
  if (rows.length > HISTORY_SERIES_MAX)
    throw telemetryOutcomeError("series_too_many", t("history_telemetry_outcome_series_too_many"));
  const seen = new Set(), pairs = [];
  for (const row of rows) {
    const device = String(row.device || "").trim(), sensor = String(row.sensor || "").trim();
    if (!historySeriesDecimal(device) || !historySeriesDecimal(sensor))
      throw telemetryOutcomeError("series_invalid", t("history_telemetry_outcome_series_invalid"));
    const identity = device + ":" + sensor;
    if (seen.has(identity))
      throw telemetryOutcomeError("series_duplicate", t("history_telemetry_outcome_series_duplicate"));
    seen.add(identity);
    pairs.push({ device, sensor });
  }
  return pairs;
}

function historySeriesPlan(start, end, bucket, pairs, rangeToken) {
  const hasRange = typeof rangeToken === "string" && rangeToken !== "";
  const kind = hasRange ? historyRangeKind(rangeToken) : "custom";
  const rolling = kind === "rolling", calendar = kind === "calendar";
  let rangeStart = start, rangeEnd = end;
  if (hasRange && kind === "unknown")
    throw telemetryOutcomeError("unsupported_range",
      t("history_telemetry_outcome_unsupported_range"));
  if (rolling || calendar) {
    if (start !== null && start !== undefined)
      throw telemetryOutcomeError("range_conflict", t("history_telemetry_outcome_range_conflict"));
    if (rolling && (end === null || end === undefined)) end = 3600;
    if (calendar) { rangeStart = null; rangeEnd = null; }
  } else {
    if (start === null || start === undefined) start = 0;
    if (end === null || end === undefined) end = 3600;
    rangeStart = start; rangeEnd = end;
  }
  if (bucket === null || bucket === undefined) bucket = 300;
  if (!Number.isSafeInteger(bucket) || bucket <= 0)
    throw new Error(t("history_telemetry_multi_invalid_params"));
  if (rolling) {
    const seconds = historyRangeTokenSeconds(rangeToken);
    if (seconds === null)
      throw telemetryOutcomeError("unsupported_range",
        t("history_telemetry_outcome_unsupported_range"));
    if (!Number.isSafeInteger(end) || !Number.isSafeInteger(end - seconds))
      throw new Error(t("history_telemetry_multi_invalid_params"));
    rangeStart = end - seconds;
    rangeEnd = end;
  } else if (!calendar) {
    if (!Number.isSafeInteger(start) || !Number.isSafeInteger(end) || end <= start ||
        !Number.isSafeInteger(end - start))
      throw new Error(t("history_telemetry_multi_invalid_params"));
  }
  return { rolling, calendar, rangeToken: hasRange ? rangeToken : null,
    start: rangeStart, end: rangeEnd, bucket, pairs };
}

function historySeriesExpected(plan) {
  return { rolling: plan.rolling, calendar: plan.calendar, token: plan.rangeToken,
    start: plan.start, end: plan.end, bucket: plan.bucket, pairs: plan.pairs };
}

function historySeriesQuery(plan, offset) {
  let q;
  if (plan.calendar) {
    q = "/history/telemetry/series?range=" + encodeURIComponent(plan.rangeToken) +
      "&bucket=" + plan.bucket;
  } else if (plan.rolling) {
    q = "/history/telemetry/series?range=" + encodeURIComponent(plan.rangeToken) +
      "&end=" + plan.end + "&bucket=" + plan.bucket;
  } else {
    q = "/history/telemetry/series?start=" + plan.start + "&end=" + plan.end +
      "&bucket=" + plan.bucket;
  }
  q += "&series=" + plan.pairs.map(pair => pair.device + ":" + pair.sensor).join(",");
  if (offset > 0) q += "&bucket_offset=" + offset;
  return q;
}

function renderHistoryTelemetryMeta(el, data) {
  if (!el) return;
  el.innerHTML = "";
  el.textContent = "";
  const bounds = data.bucket_bounds, coverage = data.coverage, series = data.series, range = data.range;
  const list = document.createElement("dl");
  list.className = "debug-dl";
  const add = (label, value) => {
    const key = document.createElement("dt"), val = document.createElement("dd");
    key.textContent = label; val.textContent = value;
    list.appendChild(key); list.appendChild(val);
  };
  add(t("history_telemetry_meta_range"), "[" + range.start + ", " + range.end + ") " +
    range.basis + " \u00b7 " + t("history_telemetry_meta_end_exclusive"));
  add(t("history_telemetry_meta_anchor"), range.anchor);
  if (range.kind === "calendar") {
    add(t("history_telemetry_meta_calendar_kind"), range.kind);
    add(t("history_telemetry_meta_calendar_range"), range.range);
    add(t("history_telemetry_meta_calendar_local_range"),
      "[" + range.local_start + ", " + range.local_end + ")");
    add(t("history_telemetry_meta_calendar_offset"), range.utc_offset_min + " min");
    add(t("history_telemetry_meta_calendar_time_basis"), range.time_basis);
  }
  add(t("history_telemetry_meta_bucket_width"), data.bucket_sec + " s");
  add(t("history_telemetry_meta_bucket_bounds"), bounds.total + " / " + bounds.returned +
    " / " + String(bounds.truncated));
  add(t("history_telemetry_meta_source"), coverage.source);
  add(t("history_telemetry_meta_complete"), String(coverage.complete));
  add(t("history_telemetry_meta_retained_capacity"),
    telemetryText(coverage.retained) + " / " + telemetryText(coverage.capacity));
  if (coverage.matching !== undefined)
    add(t("history_telemetry_meta_matching"), telemetryText(coverage.matching));
  add(t("history_telemetry_meta_evicted"), telemetryText(coverage.evicted));
  add(t("history_telemetry_meta_gaps"), telemetryText(coverage.gaps));
  add(t("history_telemetry_meta_wrapped"), telemetryText(coverage.wrapped));
  add(t("history_telemetry_meta_ring_exhausted"), telemetryText(coverage.ring_exhausted));
  if (coverage.retention_metadata !== undefined)
    add(t("history_telemetry_meta_retention"), telemetryText(coverage.retention_metadata));
  add(t("history_telemetry_meta_unknown_time"), telemetryText(coverage.unknown_time));
  add(t("history_telemetry_meta_invalid_samples"), telemetryText(coverage.invalid_samples));
  add(t("history_telemetry_meta_unreadable_slots"), telemetryText(coverage.unreadable_slots));
  add(t("history_telemetry_meta_empty_slots"), telemetryText(coverage.empty_slots));
  add(t("history_telemetry_meta_qualification"), coverage.qualification);
  add(t("history_telemetry_meta_series"), series.kind);
  add(t("history_telemetry_meta_quantity"), series.quantity);
  add(t("history_telemetry_meta_unit"), telemetryText(series.canonical_unit));
  add(t("history_telemetry_meta_conversion"), series.conversion);
  add(t("history_telemetry_meta_calibration"), series.calibration);
  el.appendChild(list);
  const notes = [];
  notes.push(t("history_telemetry_incomplete_note"));
  if (bounds.truncated) notes.push(t("history_telemetry_truncated_note"));
  if (coverage.ring_exhausted === true) notes.push(t("history_telemetry_ring_exhausted_note"));
  else if (coverage.ring_exhausted === "unknown") notes.push(t("history_telemetry_ring_unknown_note"));
  if (!data.buckets.some(b => b.count > 0)) notes.push(t("history_telemetry_empty_note"));
  for (const note of notes) {
    const p = document.createElement("p");
    p.className = "note";
    p.textContent = note;
    el.appendChild(p);
  }
}

async function loadChart(start, end, bucket, device, sensor, rangeToken) {
  cancelHistoryChart();
  const token = historyChartGeneration, generation = historyLoadGeneration;
  const canvas = historyCanvas, status = historyChartStatus, tableRoot = historyBucketEl;
  const meta = historyTelemetryMetaEl;
  const current = () => token === historyChartGeneration && generation === historyLoadGeneration;
  const hasRange = typeof rangeToken === "string" && rangeToken !== "";
  const kind = hasRange ? historyRangeKind(rangeToken) : "custom";
  const rolling = kind === "rolling", calendar = kind === "calendar";
  const hadSelection = historyTelemetryValid;
  const priorHidden = historyCommittedHidden;
  canvas.hidden = true;
  status.textContent = t("history_telemetry_loading");
  try {
    if (hasRange && kind === "unknown")
      throw telemetryOutcomeError("unsupported_range",
        t("history_telemetry_outcome_unsupported_range"));
    if (rolling || calendar) {
      if (start !== null && start !== undefined)
        throw telemetryOutcomeError("range_conflict", t("history_telemetry_outcome_range_conflict"));
      if (rolling && (end === null || end === undefined)) end = 3600;
    } else {
      if (start === null || start === undefined) start = 0;
      if (end === null || end === undefined) end = 3600;
    }
    if (bucket === null || bucket === undefined) bucket = 300;
    if (Boolean(device) !== Boolean(sensor))
      throw telemetryOutcomeError("device_sensor_pair_required",
        t("history_telemetry_outcome_device_sensor_pair_required"));
    if (!Number.isSafeInteger(bucket) || bucket <= 0 ||
        (calendar ? false : ![end].every(Number.isSafeInteger)) ||
        (!rolling && !calendar && (!Number.isSafeInteger(start) || end <= start ||
          !Number.isSafeInteger(end - start))))
      throw new Error(t("history_telemetry_invalid_params"));
    let q, expected;
    if (rolling) {
      const seconds = historyRangeTokenSeconds(rangeToken);
      if (seconds === null)
        throw telemetryOutcomeError("unsupported_range",
          t("history_telemetry_outcome_unsupported_range"));
      if (!Number.isSafeInteger(end - seconds))
        throw new Error(t("history_telemetry_invalid_params"));
      expected = { rolling: true, start: end - seconds, end, bucket, device, sensor };
      q = "/history/telemetry?range=" + encodeURIComponent(rangeToken) + "&end=" + end + "&bucket=" + bucket;
    } else if (calendar) {
      expected = { calendar: true, token: rangeToken, bucket, device, sensor };
      q = "/history/telemetry?range=" + encodeURIComponent(rangeToken) + "&bucket=" + bucket;
    } else {
      expected = { rolling: false, start, end, bucket, device, sensor };
      q = "/history/telemetry?start=" + start + "&end=" + end + "&bucket=" + bucket;
    }
    if (device) q += "&device=" + encodeURIComponent(device);
    if (sensor) q += "&sensor=" + encodeURIComponent(sensor);
    const controller = new AbortController(); historyChartController = controller;
    const data = await ownerHistoryRequest(q, controller.signal);
    if (!current() || controller.signal.aborted) return null;
    validateTelemetryEvidence(data, expected);
    renderHistoryTelemetryMeta(meta, data);
    tableRoot.innerHTML = "";
    renderHistoryBuckets(tableRoot, data);
    const samples = data.buckets.some(b => b.count > 0);
    status.textContent = (samples ? t("history_telemetry_status_success") :
      t("history_telemetry_status_empty")) + " " + t("history_telemetry_status_aggregate") + " " +
      t("history_telemetry_meta_range") + ": [" + data.range.start + ", " + data.range.end + ") " +
      data.range.basis + ", " + t("history_telemetry_meta_end_exclusive") + ". " +
      t("history_telemetry_uncertain") + ": " + telemetryText(data.uncertain) + ". " +
      (device ? t("history_telemetry_device_series") + ": " + device + " / " + sensor + "." :
        t("history_telemetry_scalar_series")) + " " +
      t("history_telemetry_coverage_status") + " " +
      t("history_telemetry_meta_ring_exhausted") + ": " +
      telemetryText(data.coverage.ring_exhausted) + "." +
      (data.bucket_bounds.truncated ? " " + t("history_telemetry_truncated_status") : "");
    historySetView("single", data.buckets, data.bucket_sec, null);
    canvas.hidden = !samples;
    historyCommittedHidden = canvas.hidden;
    historyCommittedStatus = status.textContent;
    if (historyViewMode === "history") {
      historyCommittedScale = hasRange && historyScaleForToken(rangeToken) ? rangeToken : null;
      historyScaleToken = historyCommittedScale;
      updateHistoryScaleControls();
    }
    historyTelemetryValid = true;
    historyTelemetryQuery = { mode: historyViewMode, rolling, calendar,
      rangeToken: hasRange ? rangeToken : null,
      start: data.range.start, end: data.range.end, bucket: data.bucket_sec,
      device: device || null, sensor: sensor || null,
      bucketTotal: data.bucket_bounds.total, pageCapacity: device ? 64 : 16 };
    if (!historyDownloadUrl && historyDownloadController === null) {
      const pages = historyTelemetryPageCount(historyTelemetryQuery);
      if (pages !== null && pages > HISTORY_TELEMETRY_MAX_PAGES)
        setHistoryDownloadStatus(historyFormat("history_download_too_large",
          { pages, max: HISTORY_TELEMETRY_MAX_PAGES }));
      else setHistoryDownloadStatus(t("history_download_available"));
    }
    if (historyViewMode === "now") updateHistoryNowWindow(data.range);
    return true;
  } catch (e) {
    if (!current()) return null;
    const code = telemetryOutcomeCode(e);
    if (code) {
      canvas.hidden = hadSelection ? priorHidden : true;
      status.textContent = t("history_telemetry_typed_outcome") + ": " +
        t(TELEMETRY_OUTCOME_KEYS[code]) + " (" + code + "). " +
        (hadSelection ? t("history_telemetry_previous_kept") : t("history_telemetry_previous_none"));
      if (!hadSelection) {
        historyTelemetryQuery = null;
        historyClearView();
        setHistoryDownloadStatus(t("history_download_unavailable"));
      }
    } else {
      canvas.hidden = true;
      tableRoot.innerHTML = "";
      if (meta) { meta.innerHTML = ""; meta.textContent = ""; }
      historyTelemetryValid = false;
      historyTelemetryQuery = null;
      historyCommittedHidden = true;
      historyCommittedStatus = "";
      historyCommittedScale = null;
      historyClearView();
      status.textContent = t("history_telemetry_unavailable") + ": " + e.message;
      setHistoryDownloadStatus(t("history_download_unavailable"));
    }
    if (historyViewMode === "history") {
      historyScaleToken = historyCommittedScale;
      updateHistoryScaleControls();
    }
    return false;
  } finally {
    if (current()) {
      historyChartController = null;
      updateHistoryDownloadControls();
    }
  }
}

function renderHistoryBuckets(el, data) {
  const table = document.createElement("table"), caption = document.createElement("caption");
  caption.textContent = t("history_telemetry_table_caption");
  table.appendChild(caption);
  const head = document.createElement("thead"), row = document.createElement("tr");
  for (const label of [t("history_telemetry_col_start"), t("history_telemetry_col_size"),
    t("history_telemetry_col_count"), t("history_telemetry_col_gaps"),
    t("history_telemetry_col_quality"), t("history_telemetry_col_min"),
    t("history_telemetry_col_max"), t("history_telemetry_col_mean")]) {
    const th = document.createElement("th"); th.setAttribute("scope", "col"); th.textContent = label; row.appendChild(th);
  }
  head.appendChild(row); table.appendChild(head);
  const body = document.createElement("tbody");
  for (const b of data.buckets) {
    const tr = document.createElement("tr");
    for (const value of [b.t, data.bucket_sec, b.count, b.gaps, telemetryQualityLabel(b.quality),
      ...[b.min, b.max, b.mean].map(v => b.count > 0 ? v : t("history_telemetry_no_sample"))]) {
      const td = document.createElement("td"); td.textContent = String(value); tr.appendChild(td);
    }
    body.appendChild(tr);
  }
  table.appendChild(body); el.appendChild(table);
}

function historySeriesSnapshot(state) {
  const returned = state.series.length ? state.series[0].buckets.length : 0;
  return {
    range: state.range, bucket_sec: state.bucketSec,
    bucket_bounds: { total: state.total, returned, truncated: state.nextOffset !== null },
    complete: false, time_basis: state.timeBasis, series: state.series,
  };
}

function renderHistorySeriesMeta(el, state) {
  if (!el) return;
  el.innerHTML = "";
  el.textContent = "";
  const snapshot = historySeriesSnapshot(state), range = snapshot.range;
  const list = document.createElement("dl");
  list.className = "debug-dl";
  const add = (label, value) => {
    const key = document.createElement("dt"), val = document.createElement("dd");
    key.textContent = label; val.textContent = value;
    list.appendChild(key); list.appendChild(val);
  };
  add(t("history_telemetry_meta_range"), "[" + range.start + ", " + range.end + ") " +
    range.basis + " \u00b7 " + t("history_telemetry_meta_end_exclusive"));
  add(t("history_telemetry_meta_anchor"), range.anchor);
  if (range.kind === "calendar") {
    add(t("history_telemetry_meta_calendar_kind"), range.kind);
    add(t("history_telemetry_meta_calendar_range"), range.range);
    add(t("history_telemetry_meta_calendar_local_range"),
      "[" + range.local_start + ", " + range.local_end + ")");
    add(t("history_telemetry_meta_calendar_offset"), range.utc_offset_min + " min");
    add(t("history_telemetry_meta_calendar_time_basis"), range.time_basis);
  }
  add(t("history_telemetry_meta_bucket_width"), state.bucketSec + " s");
  add(t("history_telemetry_meta_bucket_bounds"), snapshot.bucket_bounds.total + " / " +
    snapshot.bucket_bounds.returned + " / " + String(snapshot.bucket_bounds.truncated));
  add(t("history_telemetry_meta_complete"), String(snapshot.complete));
  add(t("history_telemetry_multi_series_count"), String(snapshot.series.length));
  add(t("history_telemetry_multi_page"), String(state.pages));
  el.appendChild(list);
  for (const entry of snapshot.series) {
    const row = document.createElement("p");
    row.className = "note";
    row.textContent = entry.device + ":" + entry.sensor + " \u00b7 " +
      (entry.parameter === null ? t("history_telemetry_multi_unknown_parameter") : entry.parameter) +
      " (" + (entry.unit === null ? t("history_telemetry_multi_unknown_unit") : entry.unit) + ") \u00b7 " +
      t("history_telemetry_meta_retained_capacity") + " " +
      telemetryText(entry.coverage.retained) + " / " + telemetryText(entry.coverage.capacity) +
      " \u00b7 " + t("history_telemetry_meta_ring_exhausted") + " " +
      telemetryText(entry.coverage.ring_exhausted);
    el.appendChild(row);
  }
  for (const note of [t("history_telemetry_incomplete_note"),
    t("history_telemetry_multi_gap_marker"),
    ...(snapshot.bucket_bounds.truncated ? [t("history_telemetry_truncated_note")] : [])]) {
    const p = document.createElement("p");
    p.className = "note";
    p.textContent = note;
    el.appendChild(p);
  }
}

function renderHistorySeriesTables(el, snapshot) {
  for (const entry of snapshot.series) {
    const heading = document.createElement("h4");
    heading.textContent = entry.device + ":" + entry.sensor + " \u00b7 " +
      (entry.parameter === null ? t("history_telemetry_multi_unknown_parameter") : entry.parameter) +
      " (" + (entry.unit === null ? t("history_telemetry_multi_unknown_unit") : entry.unit) + ")";
    el.appendChild(heading);
    const table = document.createElement("table"), caption = document.createElement("caption");
    caption.textContent = historyFormat("history_telemetry_multi_table_caption", {
      device: entry.device, sensor: entry.sensor,
      parameter: entry.parameter === null ? t("history_telemetry_multi_unknown_parameter") : entry.parameter,
      unit: entry.unit === null ? t("history_telemetry_multi_unknown_unit") : entry.unit,
    });
    table.appendChild(caption);
    table.setAttribute("data-series", entry.device + ":" + entry.sensor);
    const head = document.createElement("thead"), row = document.createElement("tr");
    for (const label of [t("history_telemetry_col_start"), t("history_telemetry_col_size"),
      t("history_telemetry_col_count"), t("history_telemetry_col_gaps"),
      t("history_telemetry_col_quality"), t("history_telemetry_col_min"),
      t("history_telemetry_col_max"), t("history_telemetry_col_mean")]) {
      const th = document.createElement("th"); th.setAttribute("scope", "col");
      th.textContent = label; row.appendChild(th);
    }
    head.appendChild(row); table.appendChild(head);
    const body = document.createElement("tbody");
    for (const b of entry.buckets) {
      const tr = document.createElement("tr");
      for (const value of [b.t, snapshot.bucket_sec, b.count, b.gaps,
        telemetryQualityLabel(b.quality),
        ...[b.min, b.max, b.mean].map(v => b.count > 0 ? v : t("history_telemetry_no_sample"))]) {
        const td = document.createElement("td"); td.textContent = String(value); tr.appendChild(td);
      }
      body.appendChild(tr);
    }
    table.appendChild(body); el.appendChild(table);
  }
}

function historySeriesMerge(prior, data, info, plan, offset) {
  if (offset > 0 && prior) {
    for (let i = 0; i < data.series.length; i++) {
      const entry = data.series[i], saved = prior.series[i];
      saved.coverage = entry.coverage;
      saved.buckets.push(...entry.buckets);
    }
    prior.pages += 1;
    prior.nextOffset = data.bucket_bounds.next_offset !== undefined ?
      data.bucket_bounds.next_offset : null;
    return prior;
  }
  const nextOffset = data.bucket_bounds.next_offset !== undefined ?
    data.bucket_bounds.next_offset : (info.truncated ? HISTORY_SERIES_PAGE_CAPACITY : null);
  return {
    plan, range: data.range, bucketSec: data.bucket_sec, timeBasis: data.time_basis,
    series: data.series.map(entry => ({
      device: entry.device, sensor: entry.sensor, parameter: entry.parameter,
      unit: entry.unit, coverage: entry.coverage, buckets: entry.buckets.slice(),
    })),
    total: info.total, nextOffset, pages: 1,
  };
}

function updateHistorySeriesMore() {
  if (!historySeriesMoreEl) return;
  const state = historySeriesState;
  const visible = historySeriesMode === "multi" && state !== null && state.nextOffset !== null;
  historySeriesMoreEl.hidden = !visible;
  historySeriesMoreEl.disabled = !visible || historyChartController !== null;
}

function loadHistorySeriesMore() {
  const state = historySeriesState;
  if (!state || state.nextOffset === null) return null;
  return loadMultiChart(null, null, null, null, null,
    { plan: state.plan, offset: state.nextOffset });
}

async function loadMultiChart(start, end, bucket, pairs, rangeToken, options = {}) {
  cancelHistoryChart();
  const token = historyChartGeneration, generation = historyLoadGeneration;
  const canvas = historyCanvas, status = historyChartStatus, tableRoot = historyBucketEl;
  const meta = historyTelemetryMetaEl;
  if (!canvas || !status) return null;
  const current = () => token === historyChartGeneration && generation === historyLoadGeneration;
  const offset = options.offset === undefined ? 0 : options.offset;
  const priorValid = historyMultiValid || (offset === 0 && historyTelemetryValid);
  const priorHidden = historyCommittedHidden;
  canvas.hidden = true;
  status.textContent = t("history_telemetry_multi_loading");
  if (historySeriesStatusEl) historySeriesStatusEl.textContent = t("history_telemetry_multi_loading");
  try {
    const plan = options.plan ? options.plan : historySeriesPlan(start, end, bucket,
      pairs === undefined || pairs === null ? historySeriesReadPairs() : pairs, rangeToken);
    if (offset > 0 && (!historySeriesState || historySeriesState.plan !== plan))
      throw new Error(t("history_telemetry_multi_invalid_evidence"));
    const expected = historySeriesExpected(plan);
    const controller = new AbortController();
    historyChartController = controller;
    const data = await ownerHistoryRequest(historySeriesQuery(plan, offset), controller.signal);
    if (!current() || controller.signal.aborted) return null;
    const info = validateTelemetrySeriesEvidence(data, expected, { offset });
    if (offset > 0) {
      if (JSON.stringify(data.range) !== JSON.stringify(historySeriesState.range) ||
          data.bucket_sec !== historySeriesState.bucketSec)
        throw new Error(t("history_telemetry_multi_invalid_evidence"));
      for (let i = 0; i < data.series.length; i++) {
        const prior = historySeriesState.series[i], next = data.series[i];
        if (!prior || prior.device !== next.device || prior.sensor !== next.sensor ||
            prior.parameter !== next.parameter || prior.unit !== next.unit)
          throw new Error(t("history_telemetry_multi_invalid_evidence"));
        const lastT = prior.buckets.length ? prior.buckets[prior.buckets.length - 1].t : null;
        if (next.buckets.length && lastT !== null &&
            next.buckets[0].t !== lastT + historySeriesState.bucketSec)
          throw new Error(t("history_telemetry_multi_invalid_evidence"));
      }
    }
    const merged = historySeriesMerge(historySeriesState, data, info, plan, offset);
    if (!current() || controller.signal.aborted) return null;
    historySeriesState = merged;
    historyMultiValid = true;
    historyTelemetryValid = false;
    historyTelemetryQuery = null;
    const snapshot = historySeriesSnapshot(merged);
    renderHistorySeriesMeta(meta, merged);
    tableRoot.innerHTML = "";
    tableRoot.textContent = "";
    renderHistorySeriesTables(tableRoot, snapshot);
    const samples = merged.series.some(entry => entry.buckets.some(b => b.count > 0));
    historySetView("multi", null, merged.bucketSec, merged.series);
    canvas.hidden = !samples;
    status.textContent = (samples ? t("history_telemetry_multi_status_success") :
      t("history_telemetry_multi_status_empty")) + " " +
      t("history_telemetry_meta_range") + ": [" + snapshot.range.start + ", " + snapshot.range.end + ") " +
      snapshot.range.basis + ", " + t("history_telemetry_meta_end_exclusive") + ". " +
      t("history_telemetry_multi_series_count") + ": " + snapshot.series.length + ". " +
      t("history_telemetry_meta_bucket_width") + ": " + merged.bucketSec + " s. " +
      (snapshot.bucket_bounds.truncated ? t("history_telemetry_truncated_status") : "");
    historyCommittedHidden = canvas.hidden;
    historyCommittedStatus = status.textContent;
    if (historyViewMode === "history") {
      const appliedToken = plan.rangeToken;
      historyCommittedScale = appliedToken && historyScaleForToken(appliedToken) ? appliedToken : null;
      historyScaleToken = historyCommittedScale;
      updateHistoryScaleControls();
    }
    if (historySeriesStatusEl)
      historySeriesStatusEl.textContent = t("history_telemetry_multi_status_success");
    setHistoryDownloadStatus(t("history_download_multi_unavailable"));
    return true;
  } catch (e) {
    if (!current()) return null;
    const code = telemetryOutcomeCode(e);
    const message = code ? t("history_telemetry_typed_outcome") + ": " +
      t(TELEMETRY_OUTCOME_KEYS[code]) + " (" + code + "). " :
      t("history_telemetry_unavailable") + ": " + e.message;
    if (priorValid) {
      canvas.hidden = priorHidden;
      status.textContent = message + t("history_telemetry_previous_kept");
      if (historySeriesStatusEl) historySeriesStatusEl.textContent = message;
    } else {
      canvas.hidden = true;
      if (tableRoot) { tableRoot.innerHTML = ""; tableRoot.textContent = ""; }
      if (meta) { meta.innerHTML = ""; meta.textContent = ""; }
      historyMultiValid = false;
      historySeriesState = null;
      historyCommittedHidden = true;
      historyCommittedStatus = "";
      historyCommittedScale = null;
      historyClearView();
      status.textContent = message + (code ? t("history_telemetry_previous_none") : "");
      if (historySeriesStatusEl) historySeriesStatusEl.textContent = message;
      setHistoryDownloadStatus(t("history_download_unavailable"));
    }
    if (historyViewMode === "history") {
      historyScaleToken = historyCommittedScale;
      updateHistoryScaleControls();
    }
    return false;
  } finally {
    if (current()) {
      historyChartController = null;
      updateHistorySeriesMore();
      updateHistoryDownloadControls();
    }
  }
}

function telemetryDownloadPath(frozen, offset) {
  let q;
  if (frozen.calendar) {
    q = "/history/telemetry?range=" + encodeURIComponent(frozen.rangeToken) +
      "&bucket=" + frozen.bucket;
  } else if (frozen.rolling) {
    q = "/history/telemetry?range=" + encodeURIComponent(frozen.rangeToken) +
      "&end=" + frozen.end + "&bucket=" + frozen.bucket;
  } else {
    q = "/history/telemetry?start=" + frozen.start + "&end=" + frozen.end +
      "&bucket=" + frozen.bucket;
  }
  if (frozen.device) q += "&device=" + encodeURIComponent(frozen.device);
  if (frozen.sensor) q += "&sensor=" + encodeURIComponent(frozen.sensor);
  if (offset > 0) q += "&bucket_offset=" + offset;
  return q;
}

function telemetryEvidenceSignature(data) {
  return JSON.stringify({ bucket_sec: data.bucket_sec, range: data.range, series: data.series,
    coverage: data.coverage, device: data.device === undefined ? null : data.device,
    sensor: data.sensor === undefined ? null : data.sensor });
}

function telemetryCsvCell(value) {
  let text = value === null || value === undefined ? "" : String(value);
  if (/^[=+\-@]/.test(text)) text = "'" + text;
  return '"' + text.replace(/"/g, '""') + '"';
}

function telemetryDownloadFileName(frozen, format) {
  const safe = value => String(value === null || value === undefined ? "" : value)
    .replace(/[^A-Za-z0-9._-]+/g, "_").replace(/^_+|_+$/g, "").slice(0, 64) || "none";
  const range = (frozen.rolling || frozen.calendar) ? safe(frozen.rangeToken) :
    safe(frozen.start) + "-" + safe(frozen.end);
  const parts = ["history-telemetry", safe(frozen.mode), range, "end", safe(frozen.end),
    "bucket", safe(frozen.bucket)];
  if (frozen.device || frozen.sensor) parts.push(safe(frozen.device), safe(frozen.sensor));
  return parts.join("-") + "." + format;
}

function telemetryDownloadMetadata(first, frozen, liveState, buckets, pages, uncertain) {
  const range = first.range, coverage = first.coverage, series = first.series;
  const rangeMeta = { start: range.start, end: range.end, basis: range.basis,
    start_inclusive: range.start_inclusive, end_exclusive: range.end_exclusive, anchor: range.anchor };
  if (range.kind === "calendar") Object.assign(rangeMeta, {
    kind: range.kind, range: range.range, local_start: range.local_start,
    local_end: range.local_end, utc_offset_min: range.utc_offset_min,
    time_basis: range.time_basis });
  const timeBasis = range.kind === "calendar" ? range.time_basis : range.basis;
  return {
    schema: "irr.history.telemetry.chart-data.export.v1",
    source: "history/telemetry",
    mode: frozen.mode,
    view_scope: "committed_query_not_pan_zoom_view",
    live_state: liveState,
    bucket_vs_raw: "aggregated_buckets_not_raw_samples",
    time_basis: timeBasis,
    range: rangeMeta,
    query: { range_token: (frozen.rolling || frozen.calendar) ? frozen.rangeToken : null,
      start: range.start, end: range.end, bucket_sec: first.bucket_sec,
      device: frozen.device, sensor: frozen.sensor },
    bucket_sec: first.bucket_sec,
    bucket_total: first.bucket_bounds.total,
    bucket_count: buckets.length,
    page_count: pages,
    page_capacity: frozen.device ? 64 : 16,
    series,
    coverage,
    uncertain,
    complete_history: false,
    non_complete: true,
    quality: "per_bucket_quality_reported_unknown_is_not_good",
    gaps: "per_bucket_and_coverage_gaps_reported_completeness_not_implied",
    formula_safe_csv: true,
    exact_decimal_strings: true,
  };
}

function telemetryCsvBody(metadata) {
  const range = metadata.range, coverage = metadata.coverage, series = metadata.series;
  const nullable = value => value === null || value === undefined ? "" : value;
  const rows = [
    ["schema", metadata.schema],
    ["mode", metadata.mode],
    ["live_state", nullable(metadata.live_state)],
    ["view_scope", metadata.view_scope],
    ["query_range", "[" + range.start + ", " + range.end + ")"],
    ["query_range_basis", range.basis],
    ["end_exclusive", String(range.end_exclusive)],
    ["range_anchor", range.anchor],
    ...(range.kind === "calendar" ? [
      ["calendar_kind", range.kind],
      ["calendar_range", range.range],
      ["calendar_local_start", range.local_start],
      ["calendar_local_end", range.local_end],
      ["calendar_utc_offset_min", range.utc_offset_min],
      ["calendar_time_basis", range.time_basis],
    ] : []),
    ["bucket_vs_raw", metadata.bucket_vs_raw],
    ["bucket_sec", metadata.bucket_sec],
    ["bucket_total", metadata.bucket_total],
    ["bucket_count", metadata.bucket_count],
    ["page_count", metadata.page_count],
    ["page_capacity", metadata.page_capacity],
    ["series_kind", series.kind],
    ["series_quantity", series.quantity],
    ["series_unit", nullable(series.canonical_unit)],
    ["series_conversion", series.conversion],
    ["series_calibration", series.calibration],
    ["coverage_source", coverage.source],
    ["coverage_complete", String(coverage.complete)],
    ["coverage_qualification", coverage.qualification],
    ["coverage_gaps", nullable(coverage.gaps)],
    ["coverage_retained", nullable(coverage.retained)],
    ["coverage_capacity", nullable(coverage.capacity)],
    ["coverage_ring_exhausted", String(coverage.ring_exhausted)],
    ["uncertain_samples", metadata.uncertain],
    ["complete_history", String(metadata.complete_history)],
    ["non_complete", String(metadata.non_complete)],
    ["quality_semantics", metadata.quality],
    ["gap_semantics", metadata.gaps],
    ["formula_safe", "leading_=_+_-_@_cells_are_apostrophe_prefixed"],
  ];
  const columns = [
    ["bucket_start", b => b.t],
    ["bucket_width", b => b.width],
    ["count", b => b.count],
    ["gaps", b => b.gaps],
    ["quality", b => b.quality],
    ["min", b => b.min],
    ["max", b => b.max],
    ["mean", b => b.mean],
  ];
  const lines = rows.map(([key, value]) => ["# " + key, value].map(telemetryCsvCell).join(","));
  lines.push("");
  lines.push(columns.map(([name]) => telemetryCsvCell(name)).join(","));
  for (const bucket of metadata.buckets)
    lines.push(columns.map(([, read]) => telemetryCsvCell(read(bucket))).join(","));
  return lines.join("\r\n") + "\r\n";
}

async function startTelemetryDownload(format) {
  if (format !== "csv" && format !== "json") return;
  if (historySeriesMode === "multi") {
    setHistoryDownloadStatus(t("history_download_multi_unavailable"));
    updateHistoryDownloadControls();
    return;
  }
  if (!historyDownloadAvailable()) return;
  const frozen = { ...historyTelemetryQuery };
  const frozenPages = historyTelemetryPageCount(frozen);
  if (frozenPages === null || frozenPages > HISTORY_TELEMETRY_MAX_PAGES) {
    setHistoryDownloadStatus(historyFormat("history_download_too_large",
      { pages: frozenPages === null ? "?" : frozenPages, max: HISTORY_TELEMETRY_MAX_PAGES }));
    return;
  }
  const liveState = frozen.mode === "now" ? (historyNowPaused ? "paused" : "live") : null;
  discardHistoryDownload();
  const token = ++historyDownloadGeneration;
  const controller = new AbortController();
  historyDownloadController = controller;
  const expected = { rolling: frozen.rolling, calendar: frozen.calendar,
    token: frozen.rangeToken, start: frozen.start, end: frozen.end,
    bucket: frozen.bucket, device: frozen.device || "", sensor: frozen.sensor || "" };
  const capacity = expected.device ? 64 : 16;
  setHistoryDownloadStatus(t("history_download_preparing"));
  updateHistoryDownloadControls();
  try {
    const buckets = [];
    let offset = 0, pages = 0, total = null, requiredPages = null;
    let signature = null, firstPage = null, lastT = null, uncertainTotal = 0;
    for (;;) {
      if (pages >= HISTORY_TELEMETRY_MAX_PAGES)
        throw new Error(historyFormat("history_download_too_large",
          { pages: requiredPages === null ? ">?" : requiredPages, max: HISTORY_TELEMETRY_MAX_PAGES }));
      const data = await ownerHistoryRequest(telemetryDownloadPath(frozen, offset), controller.signal);
      if (token !== historyDownloadGeneration || controller.signal.aborted) return;
      if (typeof document !== "undefined" && document.hidden === true) { discardHistoryDownload(); return; }
      validateTelemetryEvidence(data, expected, { offset });
      const pageSignature = telemetryEvidenceSignature(data);
      if (signature === null) {
        signature = pageSignature;
        firstPage = data;
        total = data.bucket_bounds.total;
        requiredPages = Math.max(1, Math.ceil(total / capacity));
        if (requiredPages > HISTORY_TELEMETRY_MAX_PAGES)
          throw new Error(historyFormat("history_download_too_large",
            { pages: requiredPages, max: HISTORY_TELEMETRY_MAX_PAGES }));
      } else if (pageSignature !== signature) {
        throw new Error(t("history_download_changed"));
      }
      if (data.uncertain !== undefined) uncertainTotal += data.uncertain;
      for (const b of data.buckets) {
        if (lastT !== null && b.t <= lastT) throw new Error(t("history_download_changed"));
        lastT = b.t;
        buckets.push({ t: b.t, width: data.bucket_sec, count: b.count, gaps: b.gaps,
          quality: b.quality === undefined ? null : b.quality, min: b.min, max: b.max, mean: b.mean });
      }
      ++pages;
      const bounds = data.bucket_bounds;
      const next = bounds.next_offset !== undefined ? bounds.next_offset :
        (bounds.truncated ? offset + capacity : null);
      if (next === null) {
        if (bounds.truncated !== false || offset + capacity < total)
          throw new Error(t("history_download_changed"));
        break;
      }
      if (!telemetryUint(next) || next <= offset || next > total)
        throw new Error(t("history_download_changed"));
      offset = next;
    }
    if (firstPage === null || pages !== requiredPages) throw new Error(t("history_download_changed"));
    if (token !== historyDownloadGeneration || controller.signal.aborted) return;
    if (typeof document !== "undefined" && document.hidden === true) { discardHistoryDownload(); return; }
    const metadata = { ...telemetryDownloadMetadata(firstPage, frozen, liveState, buckets, pages,
      uncertainTotal), buckets };
    const body = format === "json" ? JSON.stringify(metadata, null, 2) + "\n" :
      telemetryCsvBody(metadata);
    historyDownloadUrl = URL.createObjectURL(new Blob([body],
      { type: format === "json" ? "application/json" : "text/csv;charset=utf-8" }));
    if (historyDownloadLinkEl) {
      historyDownloadLinkEl.href = historyDownloadUrl;
      historyDownloadLinkEl.download = telemetryDownloadFileName(frozen, format);
      historyDownloadLinkEl.textContent = t(format === "json" ? "history_download_json" : "history_download_csv");
      historyDownloadLinkEl.hidden = false;
      if (typeof historyDownloadLinkEl.click === "function") historyDownloadLinkEl.click();
    }
    setHistoryDownloadStatus(historyFormat("history_download_ready",
      { count: buckets.length, format: format === "json" ? "JSON" : "CSV" }));
  } catch (e) {
    if (token !== historyDownloadGeneration || controller.signal.aborted) return;
    if (typeof document !== "undefined" && document.hidden === true) { discardHistoryDownload(); return; }
    revokeHistoryDownloadUrl();
    setHistoryDownloadStatus(t("history_download_failed") + ": " + e.message);
  } finally {
    if (token === historyDownloadGeneration) {
      historyDownloadController = null;
      updateHistoryDownloadControls();
    }
  }
}

async function loadUsage(startText = "", endText = "") {
  cancelHistoryUsage();
  const token = historyUsageGeneration, generation = historyLoadGeneration, el = historyUsageEl;
  const current = () => token === historyUsageGeneration && generation === historyLoadGeneration;
  let controller;
  try {
    const parse = text => {
      if (text === "") return null;
      if (typeof text !== "string" || !/^(0|[1-9][0-9]*|-[1-9][0-9]*)$/.test(text) || !Number.isSafeInteger(Number(text)))
        throw new Error(t("history_usage_invalid_range"));
      return Number(text);
    };
    const start = parse(startText), end = parse(endText);
    if (start !== null && end !== null && start > end) throw new Error(t("history_usage_invalid_range"));
    const query = [start === null ? null : "start=" + start, end === null ? null : "end=" + end].filter(v => v !== null).join("&");
    controller = new AbortController(); historyUsageController = controller;
    el.textContent = t("history_owner_loading");
    const data = await ownerHistoryRequest("/history/usage" + (query ? "?" + query : ""), controller.signal);
    if (!current() || controller.signal.aborted) return;
    const coverage = data.coverage, range = data.range;
    const counts = ["retained_count", "capacity", "evictions", "gaps", "unreadable_count", "watering_count", "unknown_time_count", "invalid_sample_count"];
    if (!range || range.start !== start || range.end !== end || range.semantics !== "[start,end)" ||
        range.applied !== (start !== null || end !== null) || !coverage || coverage.source !== "hot" ||
        coverage.source_policy !== "hot_only" || coverage.complete !== false || coverage.qualification !== "retained_only" ||
        coverage.aggregation !== "legacy_watering_scalar" || coverage.owner_ledger !== false || coverage.per_zone !== false ||
        coverage.unknown_time_policy !== (range.applied ? "excluded" : "included_legacy_no_range") ||
        counts.some(key => !Number.isSafeInteger(coverage[key]) || coverage[key] < 0) ||
        coverage.retained_count > coverage.capacity || coverage.watering_count > coverage.retained_count ||
        coverage.unknown_time_count > coverage.watering_count || coverage.invalid_sample_count > coverage.watering_count ||
        !Number.isSafeInteger(data.count) || data.count < 0 || data.count > coverage.watering_count ||
        ["total_ml", "min_ml", "max_ml", "mean_ml"].some(key => !Number.isSafeInteger(data[key])) ||
        (data.count === 0 ? [data.total_ml, data.min_ml, data.max_ml, data.mean_ml].some(v => v !== 0) :
          data.min_ml > data.mean_ml || data.mean_ml > data.max_ml))
      throw new Error(t("history_usage_invalid_evidence"));
    renderUsage(el, data);
  } catch (e) {
    if (current()) {
      renderUsage(el, null);
      const error = document.createElement("p"); error.className = "error"; error.setAttribute("role", "alert");
      error.textContent = e.message; el.appendChild(error);
    }
  } finally {
    if (current()) historyUsageController = null;
  }
}

/* Watering journal: requested vs measured volume (measured = value). */
async function loadJournal() {
  try {
    const data = await getJson("/history/logs?channel=watering&limit=50");
    renderJournal(historyJournalEl, data.entries || []);
  } catch (e) {
    renderJournal(historyJournalEl, []);
  }
}

function renderJournal(el, entries) {
  el.innerHTML = "";
  const wrap = document.createElement("div");
  wrap.className = "scroll";
  const table = document.createElement("table");
  const thead = document.createElement("thead");
  const hr = document.createElement("tr");
  for (const k of ["log_timestamp", "history_requested", "history_measured"]) {
    const th = document.createElement("th");
    th.textContent = t(k);
    hr.appendChild(th);
  }
  thead.appendChild(hr);
  table.appendChild(thead);
  const tbody = document.createElement("tbody");
  if (!entries || entries.length === 0) {
    const tr = document.createElement("tr");
    const td = document.createElement("td");
    td.colSpan = 3;
    td.textContent = t("log_no_entries");
    tr.appendChild(td);
    tbody.appendChild(tr);
  } else {
    for (const e of entries) {
      const tr = document.createElement("tr");
      tr.appendChild(tdText(e.time_valid ? formatTs(e.ts_epoch) : "\u2014"));
      tr.appendChild(tdText("\u2014")); /* requested volume not tracked */
      tr.appendChild(tdText(e.value + " ml"));
      tbody.appendChild(tr);
    }
  }
  table.appendChild(tbody);
  wrap.appendChild(table);
  el.appendChild(wrap);
}

function renderUsage(el, data) {
  el.innerHTML = "";
  el.textContent = "";
  if (!data) {
    const p = document.createElement("p");
    p.textContent = t("status_unavailable");
    el.appendChild(p);
    return;
  }
  const dl = document.createElement("dl");
  dl.className = "debug-dl";
  const retained = data.coverage.watering_count;
  const emptySource = retained === 0;
  const partial = !emptySource && data.count < retained;
  const total = document.createElement("dt");
  total.textContent = t("usage_total");
  const totalDd = document.createElement("dd");
  totalDd.textContent = emptySource ? t("status_unavailable") :
    data.total_ml + " ml" + (partial ? " (" + t("history_usage_partial_subtotal") + ")" : "");
  const count = document.createElement("dt");
  count.textContent = t("usage_count");
  const countDd = document.createElement("dd");
  countDd.textContent = data.count;
  const mean = document.createElement("dt");
  mean.textContent = t("usage_mean");
  const meanDd = document.createElement("dd");
  meanDd.textContent = data.count === 0 ? t("status_unavailable") : data.mean_ml + " ml";
  dl.appendChild(total); dl.appendChild(totalDd);
  dl.appendChild(count); dl.appendChild(countDd);
  dl.appendChild(mean); dl.appendChild(meanDd);
  el.appendChild(dl);
  const note = document.createElement("p"); note.textContent = t("history_usage_coverage_note"); el.appendChild(note);
  if (emptySource) {
    const empty = document.createElement("p"); empty.setAttribute("role", "status");
    empty.textContent = t("history_usage_empty_source");
    el.appendChild(empty);
  } else if (partial) {
    const part = document.createElement("p");
    part.textContent = t("history_usage_partial_note");
    el.appendChild(part);
  }
  const evidence = document.createElement("dl"); evidence.className = "debug-dl";
  const coverage = data.coverage;
  const unbounded = t("history_usage_unbounded");
  for (const [label, value] of [
    [t("history_usage_range_utc"), (data.range.start ?? unbounded) + " / " + (data.range.end ?? unbounded)],
    [t("history_usage_range_applied"), String(data.range.applied)],
    [t("history_usage_source_policy"), coverage.source_policy],
    [t("history_usage_complete_history"), String(coverage.complete)],
    [t("history_usage_retained_capacity"), coverage.retained_count + " / " + coverage.capacity],
    [t("history_usage_evictions"), coverage.evictions],
    [t("history_usage_recorded_gaps"), coverage.gaps],
    [t("history_usage_unreadable_records"), coverage.unreadable_count],
    [t("history_usage_retained_scalars"), coverage.watering_count],
    [t("history_usage_unknown_time_scalars"), coverage.unknown_time_count],
    [t("history_usage_unknown_time_policy"), coverage.unknown_time_policy],
    [t("history_usage_invalid_samples_source"), coverage.invalid_sample_count]]) {
    const key = document.createElement("dt"), val = document.createElement("dd");
    key.textContent = label; val.textContent = String(value); evidence.appendChild(key); evidence.appendChild(val);
  }
  el.appendChild(evidence);
}

function historyCanonicalUsageField(id, labelText) {
  const lab = document.createElement("label");
  lab.className = "field";
  const span = document.createElement("span");
  span.textContent = labelText;
  const input = document.createElement("input");
  input.type = "text";
  input.id = id;
  input.inputMode = "numeric";
  input.maxLength = 19;
  input.value = "";
  lab.appendChild(span);
  lab.appendChild(input);
  lab.input = input;
  return lab;
}

function appendCanonicalUsagePanel(parent) {
  const panel = document.createElement("div");
  panel.className = "panel";
  panel.id = "history-canonical-usage-panel";
  const title = document.createElement("h3");
  title.textContent = t("history_canonical_usage");
  panel.appendChild(title);
  const note = document.createElement("p");
  note.className = "note";
  note.textContent = t("history_canonical_usage_note");
  panel.appendChild(note);
  const form = document.createElement("form");
  form.className = "inline-form";
  const start = historyCanonicalUsageField("canonical-usage-start", t("history_canonical_usage_start"));
  const end = historyCanonicalUsageField("canonical-usage-end", t("history_canonical_usage_end"));
  const apply = document.createElement("button");
  apply.type = "submit";
  apply.textContent = t("history_canonical_usage_apply");
  const reset = document.createElement("button");
  reset.type = "button";
  reset.textContent = t("history_canonical_usage_reset");
  for (const field of [start, end, apply, reset]) form.appendChild(field);
  panel.appendChild(form);
  const body = document.createElement("div");
  body.id = "history-canonical-usage-body";
  panel.appendChild(body);
  const status = document.createElement("p");
  status.id = "history-canonical-usage-status";
  status.setAttribute("role", "status");
  panel.appendChild(status);
  const error = document.createElement("p");
  error.id = "history-canonical-usage-error";
  error.className = "error";
  error.setAttribute("role", "alert");
  panel.appendChild(error);
  parent.appendChild(panel);
  historyCanonicalUsageEl = body;
  historyCanonicalUsageStatusEl = status;
  historyCanonicalUsageErrorEl = error;
  historyCanonicalUsageValid = false;
  form.addEventListener("submit", ev => {
    ev.preventDefault();
    return loadCanonicalUsage(start.input.value, end.input.value);
  });
  reset.addEventListener("click", () => {
    start.input.value = end.input.value = "";
    return loadCanonicalUsage();
  });
}

function canonicalUsageTime(text) {
  if (text === "") return null;
  if (typeof text !== "string" || !/^(0|[1-9][0-9]*)$/.test(text) || text.length > 19 ||
      (text.length === 19 && text > "9223372036854775807")) {
    const error = new Error(t("history_canonical_usage_invalid_range"));
    error.canonicalUsageRange = true;
    throw error;
  }
  return text;
}

function canonicalUsageEvidence(data) {
  if (!data || typeof data !== "object" || Array.isArray(data)) return false;
  if (!historyUint(data.volume_ul)) return false;
  if (["qualified_operations", "zero_operations", "unknown_operations", "retained_events"]
    .some(key => !Number.isSafeInteger(data[key]) || data[key] < 0)) return false;
  if (typeof data.truncated !== "boolean" || data.complete !== false ||
      data.time_basis !== "owner_monotonic_us_not_utc") return false;
  if (data.zero_operations > data.qualified_operations) return false;
  if (data.qualified_operations + data.unknown_operations > data.retained_events) return false;
  return true;
}

function canonicalUsageError(e) {
  if (e && e.canonicalUsageRange) return e.message;
  if (e && e.canonicalUsageInvalid) return t("history_canonical_usage_error_malformed");
  if (e && e.status === 400) return t("history_canonical_usage_error_bad_request") + ": " + e.message;
  if (e && e.status === 503) return t("history_canonical_usage_error_unavailable") + ": " + e.message;
  return t("history_canonical_usage_error_unavailable") + ": " + (e && e.message ? e.message : e);
}

function renderCanonicalUsage(el, data) {
  el.innerHTML = "";
  el.textContent = "";
  const dl = document.createElement("dl");
  dl.className = "debug-dl";
  for (const [label, value] of [
    [t("history_canonical_usage_volume"), data.volume_ul + " uL"],
    [t("history_canonical_usage_qualified"), data.qualified_operations],
    [t("history_canonical_usage_zero"), data.zero_operations],
    [t("history_canonical_usage_unknown"), data.unknown_operations],
    [t("history_canonical_usage_retained"), data.retained_events],
    [t("history_canonical_usage_truncated"), String(data.truncated)],
    [t("history_canonical_usage_complete"), String(data.complete)],
    [t("history_canonical_usage_time_basis"), data.time_basis]]) {
    const key = document.createElement("dt"), val = document.createElement("dd");
    key.textContent = label;
    val.textContent = String(value);
    dl.appendChild(key);
    dl.appendChild(val);
  }
  el.appendChild(dl);
  const retained = document.createElement("p");
  retained.setAttribute("role", "status");
  retained.textContent = historyFormat("history_canonical_usage_status",
    { retained: data.retained_events, truncated: String(data.truncated), complete: String(data.complete) });
  el.appendChild(retained);
  const note = document.createElement("p");
  note.textContent = t("history_canonical_usage_not_total");
  el.appendChild(note);
  const timeBasis = document.createElement("p");
  timeBasis.textContent = t("history_canonical_usage_time_basis_note");
  el.appendChild(timeBasis);
  if (data.retained_events === 0) {
    const empty = document.createElement("p");
    empty.setAttribute("role", "status");
    empty.textContent = t("history_canonical_usage_empty");
    el.appendChild(empty);
  }
  if (data.unknown_operations > 0) {
    const unknown = document.createElement("p");
    unknown.setAttribute("role", "status");
    unknown.textContent = t("history_canonical_usage_unknown_note");
    el.appendChild(unknown);
  }
  if (data.truncated) {
    const truncated = document.createElement("p");
    truncated.textContent = t("history_canonical_usage_truncated_note");
    el.appendChild(truncated);
  }
}

async function loadCanonicalUsage(startText = "", endText = "") {
  cancelHistoryCanonicalUsage();
  const token = historyCanonicalUsageGeneration, generation = historyLoadGeneration;
  const el = historyCanonicalUsageEl, statusEl = historyCanonicalUsageStatusEl;
  const errorEl = historyCanonicalUsageErrorEl;
  const current = () => token === historyCanonicalUsageGeneration && generation === historyLoadGeneration;
  if (!el) return;
  if (statusEl) statusEl.textContent = "";
  if (errorEl) errorEl.textContent = "";
  let controller;
  try {
    const start = canonicalUsageTime(startText), end = canonicalUsageTime(endText);
    if (start !== null && end !== null && historyIdLess(end, start)) {
      const error = new Error(t("history_canonical_usage_invalid_range"));
      error.canonicalUsageRange = true;
      throw error;
    }
    const query = [start === null ? null : "start=" + start, end === null ? null : "end=" + end]
      .filter(value => value !== null).join("&");
    controller = new AbortController();
    historyCanonicalUsageController = controller;
    if (statusEl) statusEl.textContent = t("history_canonical_usage_loading");
    const data = await ownerHistoryRequest("/history/usage/canonical" + (query ? "?" + query : ""), controller.signal);
    if (!current() || controller.signal.aborted) return;
    if (!canonicalUsageEvidence(data)) {
      const error = new Error(t("history_canonical_usage_invalid_evidence"));
      error.canonicalUsageInvalid = true;
      throw error;
    }
    historyCanonicalUsageValid = true;
    renderCanonicalUsage(el, data);
  } catch (e) {
    if (!current() || (controller && controller.signal.aborted)) return;
    if (statusEl) statusEl.textContent = "";
    if (errorEl) errorEl.textContent = canonicalUsageError(e);
    if (!historyCanonicalUsageValid) {
      el.innerHTML = "";
      el.textContent = "";
      if (!(e && e.canonicalUsageRange)) {
        const unavailable = document.createElement("p");
        unavailable.textContent = t("history_canonical_usage_unavailable");
        el.appendChild(unavailable);
      }
    }
  } finally {
    if (current()) historyCanonicalUsageController = null;
  }
}

async function loadHistoryLogs(cursor) {
  try {
    const q = "/history/logs?channel=" + historyChannel + "&limit=20"
      + (cursor != null ? "&cursor=" + cursor : "");
    const data = await getJson(q);
    if (cursor == null) {
      historyLogs = [];
    }
    historyLogs = historyLogs.concat(data.entries || []);
    historyCursor = data.next_cursor;
    renderLogList(historyLogEl, historyLogs, {
      nextCursor: data.next_cursor,
      onMore: () => loadHistoryLogs(historyCursor),
    });
  } catch (e) {
    renderLogList(historyLogEl, [], {});
  }
}

function historyRangeField() {
  const lab = document.createElement("label");
  lab.className = "field";
  const span = document.createElement("span");
  span.textContent = t("history_telemetry_range_label");
  const select = document.createElement("select");
  select.id = "history-range";
  const custom = document.createElement("option");
  custom.value = "";
  custom.textContent = t("history_telemetry_range_custom");
  select.appendChild(custom);
  lab.appendChild(span);
  lab.appendChild(select);
  lab.select = select;
  historyRangeEl = select;
  return lab;
}

function historyNumberField(id, labelText, value) {
  const lab = document.createElement("label");
  lab.className = "field";
  const span = document.createElement("span");
  span.textContent = labelText;
  const input = document.createElement("input");
  input.type = "number";
  input.id = id;
  input.value = value;
  lab.appendChild(span);
  lab.appendChild(input);
  lab.input = input;
  return lab;
}

function historyTextField(id, labelText, value) {
  const lab = document.createElement("label");
  lab.className = "field";
  const span = document.createElement("span");
  span.textContent = labelText;
  const input = document.createElement("input");
  input.type = "text";
  input.id = id;
  input.placeholder = id === "device" ? "VC-0001" : "moisture";
  input.value = value || "";
  lab.appendChild(span);
  lab.appendChild(input);
  lab.input = input;
  return lab;
}

function exportLink(format, label) {
  const a = document.createElement("a");
  a.className = "export-link";
  a.href = API + "/history/export?format=" + format;
  a.target = "_blank";
  a.rel = "noopener";
  a.textContent = label;
  return a;
}
