/* Chart: telemetry bucket min/max whiskers and mean line with breaks. */

const CHART_CANVAS_WIDTH = 640;
const CHART_SINGLE_PAD = 30;
const CHART_SERIES_LEFT_PAD = 46;
const CHART_SERIES_RIGHT_PAD = 12;

/* Shared plot geometry lets the view layer map pointer x to a bucket without
 * duplicating canvas layout constants. */
function chartPlotBox(kind) {
  return kind === "multi" ?
    { width: CHART_CANVAS_WIDTH, left: CHART_SERIES_LEFT_PAD, right: CHART_SERIES_RIGHT_PAD } :
    { width: CHART_CANVAS_WIDTH, left: CHART_SINGLE_PAD, right: CHART_SINGLE_PAD };
}

/* Clamp a view-only bucket window to the committed bucket array. */
function chartViewBounds(count, options) {
  if (!Number.isInteger(count) || count <= 0) return { start: 0, end: -1 };
  const start = options && Number.isInteger(options.startIndex) ?
    Math.max(0, Math.min(count - 1, options.startIndex)) : 0;
  const end = options && Number.isInteger(options.endIndex) ?
    Math.max(start, Math.min(count - 1, options.endIndex)) : count - 1;
  return { start, end };
}

function renderChart(canvas, buckets, bucketSec, options) {
  const width = CHART_CANVAS_WIDTH;
  const height = 220;
  const pad = CHART_SINGLE_PAD;
  const all = Array.isArray(buckets) ? buckets : [];
  const view = chartViewBounds(all.length, options);
  const visible = view.end >= view.start ? all.slice(view.start, view.end + 1) : [];
  canvas.width = width;
  canvas.height = height;
  const ctx = canvas.getContext("2d");
  if (!ctx) return; /* The equivalent bucket table remains available without Canvas. */
  ctx.clearRect(0, 0, width, height);

  if (visible.length === 0) {
    ctx.fillStyle = "#888";
    ctx.fillText(t("log_no_entries"), pad, height / 2);
    return;
  }

  const means = visible.map((b) => (b && b.count > 0 && Number.isFinite(b.mean) ? b.mean : null));
  const vals = visible.flatMap((b, i) => means[i] == null ? [] :
    [b.min, b.mean, b.max].filter(Number.isFinite));
  const lo = vals.length ? Math.min.apply(null, vals) : 0;
  const hi = vals.length ? Math.max.apply(null, vals) : 1;
  const span = (hi - lo) || 1;

  const innerW = width - pad * 2;
  const innerH = height - pad * 2;
  const step = visible.length > 1 ? innerW / (visible.length - 1) : 0;

  const timed = visible.length > 1 && visible.every(b => Number.isSafeInteger(b.t)) && visible[visible.length - 1].t > visible[0].t;
  const x = (i) => timed ? pad + innerW * (visible[i].t - visible[0].t) / (visible[visible.length - 1].t - visible[0].t) :
    pad + (step ? i * step : innerW / 2);
  const y = (v) => pad + innerH - ((v - lo) / span) * innerH;

  /* Axes. */
  ctx.strokeStyle = "#ccc";
  ctx.beginPath();
  ctx.moveTo(pad, pad);
  ctx.lineTo(pad, pad + innerH);
  ctx.lineTo(pad + innerW, pad + innerH);
  ctx.stroke();

  ctx.fillStyle = "#888";
  ctx.fillText(String(hi), 4, pad + 4);
  ctx.fillText(String(lo), 4, pad + innerH);

  /* Whiskers preserve the measured range without implying raw sample order. */
  ctx.strokeStyle = "#2684ff";
  ctx.lineWidth = 1;
  ctx.beginPath();
  for (let i = 0; i < visible.length; i++) {
    const b = visible[i];
    if (means[i] == null || !Number.isFinite(b.min) || !Number.isFinite(b.max)) continue;
    const px = x(i), top = y(b.max), bottom = y(b.min);
    ctx.moveTo(px, top); ctx.lineTo(px, bottom);
    ctx.moveTo(px - 4, top); ctx.lineTo(px + 4, top);
    ctx.moveTo(px - 4, bottom); ctx.lineTo(px + 4, bottom);
  }
  ctx.stroke();

  /* Mean line with breaks where a bucket has no data. */
  let last = null;
  ctx.strokeStyle = "#2684ff";
  ctx.lineWidth = 2;
  ctx.beginPath();
  for (let i = 0; i < visible.length; i++) {
    const v = means[i];
    if (v == null) {
      last = null;
      continue;
    }
    const px = x(i);
    const py = y(v);
    if (last == null || (bucketSec > 0 && visible[i].t - visible[last].t !== bucketSec)) {
      ctx.moveTo(px, py);
    } else {
      ctx.lineTo(px, py);
    }
    last = i;
  }
  ctx.stroke();

  /* Points. */
  ctx.fillStyle = "#2684ff";
  for (let i = 0; i < visible.length; i++) {
    const v = means[i];
    if (v == null) {
      continue;
    }
    ctx.beginPath();
    ctx.arc(x(i), y(v), 3, 0, Math.PI * 2);
    ctx.fill();
  }

  /* Pointer/keyboard cursor is view-only and never changes the evidence. */
  if (options && Number.isInteger(options.cursorIndex)) {
    const rel = options.cursorIndex - view.start;
    if (rel >= 0 && rel < visible.length) {
      ctx.strokeStyle = "#555";
      ctx.lineWidth = 1;
      ctx.beginPath();
      ctx.moveTo(x(rel), pad);
      ctx.lineTo(x(rel), pad + innerH);
      ctx.stroke();
    }
  }
}

const CHART_SERIES_PALETTE = ["#2684ff", "#c026d3", "#16a34a", "#d97706"];
const CHART_SERIES_GAP_COLOR = "#b45309";

function chartSeriesLabel(entry) {
  const parameter = entry && typeof entry.parameter === "string" && entry.parameter !== "" ?
    entry.parameter : "?";
  const unit = entry && typeof entry.unit === "string" && entry.unit !== "" ? entry.unit : "?";
  return String(entry && entry.device) + ":" + String(entry && entry.sensor) +
    " \u00b7 " + parameter + " (" + unit + ")";
}

function renderSeriesChart(canvas, seriesList, bucketSec, options) {
  const width = CHART_CANVAS_WIDTH;
  const leftPad = CHART_SERIES_LEFT_PAD;
  const rightPad = CHART_SERIES_RIGHT_PAD;
  const topPad = 16;
  const laneHeight = 120;
  const laneGap = 18;
  const axisHeight = 34;
  const lanes = Array.isArray(seriesList) ? seriesList.filter(entry => entry && typeof entry === "object") : [];
  const height = topPad + Math.max(1, lanes.length) * (laneHeight + laneGap) + axisHeight;
  canvas.width = width;
  canvas.height = height;
  const ctx = canvas.getContext("2d");
  if (!ctx) return;
  ctx.clearRect(0, 0, width, height);
  if (lanes.length === 0) {
    ctx.fillStyle = "#888";
    ctx.fillText(t("log_no_entries"), leftPad, height / 2);
    return;
  }

  const slotCount = lanes.reduce((max, entry) =>
    Math.max(max, Array.isArray(entry.buckets) ? entry.buckets.length : 0), 0);
  const view = chartViewBounds(slotCount, options);
  const visibleCount = Math.max(0, view.end - view.start + 1);
  const slotTime = (index) => {
    for (const entry of lanes) {
      const b = Array.isArray(entry.buckets) ? entry.buckets[index] : null;
      if (b && Number.isSafeInteger(b.t)) return b.t;
    }
    return null;
  };
  const times = Array.from({ length: visibleCount }, (_, i) => slotTime(view.start + i));
  const timed = visibleCount > 1 && times.every(v => Number.isSafeInteger(v)) && times[visibleCount - 1] > times[0];
  const innerW = width - leftPad - rightPad;
  const step = visibleCount > 1 ? innerW / (visibleCount - 1) : 0;
  const x = (index) => {
    const rel = index - view.start;
    return timed ?
      leftPad + innerW * (times[rel] - times[0]) / (times[visibleCount - 1] - times[0]) :
      leftPad + (step ? rel * step : innerW / 2);
  };

  lanes.forEach((entry, laneIndex) => {
    const laneTop = topPad + laneIndex * (laneHeight + laneGap);
    const laneBottom = laneTop + laneHeight;
    const color = CHART_SERIES_PALETTE[laneIndex % CHART_SERIES_PALETTE.length];
    const buckets = Array.isArray(entry.buckets) ? entry.buckets : [];
    const means = buckets.map(b => b && b.count > 0 && Number.isFinite(b.mean) ? b.mean : null);
    const values = buckets.flatMap((b, i) => (i < view.start || i > view.end || means[i] == null) ? [] :
      [b.min, b.mean, b.max].filter(Number.isFinite));
    const lo = values.length ? Math.min.apply(null, values) : 0;
    const hi = values.length ? Math.max.apply(null, values) : 1;
    const span = (hi - lo) || 1;
    const y = (value) => laneBottom - ((value - lo) / span) * laneHeight;

    ctx.strokeStyle = "#ccc";
    ctx.lineWidth = 1;
    ctx.beginPath();
    ctx.moveTo(leftPad, laneTop);
    ctx.lineTo(leftPad, laneBottom);
    ctx.lineTo(leftPad + innerW, laneBottom);
    ctx.stroke();

    ctx.fillStyle = "#666";
    ctx.fillText(String(hi), 4, laneTop + 8);
    ctx.fillText(String(lo), 4, laneBottom);
    ctx.fillStyle = color;
    ctx.fillText(chartSeriesLabel(entry), leftPad + 4, laneTop + 10);

    ctx.strokeStyle = color;
    ctx.lineWidth = 1;
    ctx.beginPath();
    for (let i = view.start; i <= view.end && i < buckets.length; i++) {
      const b = buckets[i];
      if (means[i] == null || !Number.isFinite(b.min) || !Number.isFinite(b.max)) continue;
      const px = x(i), top = y(b.max), bottom = y(b.min);
      ctx.moveTo(px, top); ctx.lineTo(px, bottom);
      ctx.moveTo(px - 4, top); ctx.lineTo(px + 4, top);
      ctx.moveTo(px - 4, bottom); ctx.lineTo(px + 4, bottom);
    }
    ctx.stroke();

    let last = null;
    ctx.lineWidth = 2;
    ctx.beginPath();
    for (let i = view.start; i <= view.end && i < buckets.length; i++) {
      const v = means[i];
      if (v == null) { last = null; continue; }
      const px = x(i), py = y(v);
      if (last == null || (bucketSec > 0 && buckets[i].t - buckets[last].t !== bucketSec))
        ctx.moveTo(px, py);
      else ctx.lineTo(px, py);
      last = i;
    }
    ctx.stroke();

    ctx.fillStyle = color;
    for (let i = view.start; i <= view.end && i < buckets.length; i++) {
      const v = means[i];
      if (v == null) continue;
      ctx.beginPath();
      ctx.arc(x(i), y(v), 3, 0, Math.PI * 2);
      ctx.fill();
    }

    ctx.strokeStyle = CHART_SERIES_GAP_COLOR;
    ctx.lineWidth = 1;
    ctx.beginPath();
    for (let i = view.start; i <= view.end && i < buckets.length; i++) {
      const b = buckets[i];
      if (!b || b.count > 0) continue;
      const px = x(i);
      ctx.moveTo(px - 3, laneBottom - 6); ctx.lineTo(px + 3, laneBottom);
      ctx.moveTo(px + 3, laneBottom - 6); ctx.lineTo(px - 3, laneBottom);
    }
    ctx.stroke();
  });

  const axisY = topPad + lanes.length * (laneHeight + laneGap) - laneGap + 8;
  ctx.strokeStyle = "#ccc";
  ctx.lineWidth = 1;
  ctx.beginPath();
  ctx.moveTo(leftPad, axisY);
  ctx.lineTo(leftPad + innerW, axisY);
  ctx.stroke();
  ctx.fillStyle = "#666";
  if (visibleCount > 0) {
    ctx.fillText("t=" + String(times[0]), leftPad, axisY + 14);
    if (visibleCount > 1) ctx.fillText("t=" + String(times[visibleCount - 1]), leftPad + innerW - 60, axisY + 14);
  }

  /* Cursor line spans every lane so per-dimension values stay correlated. */
  if (options && Number.isInteger(options.cursorIndex)) {
    const rel = options.cursorIndex - view.start;
    if (rel >= 0 && rel < visibleCount) {
      ctx.strokeStyle = "#555";
      ctx.lineWidth = 1;
      ctx.beginPath();
      ctx.moveTo(x(view.start + rel), topPad);
      ctx.lineTo(x(view.start + rel), axisY);
      ctx.stroke();
    }
  }
}
