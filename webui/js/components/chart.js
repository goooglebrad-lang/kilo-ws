/* Chart: lightweight Canvas plot of telemetry buckets (mean line with breaks). */

function renderChart(canvas, buckets, bucketSec) {
  const width = 640;
  const height = 220;
  const pad = 30;
  canvas.width = width;
  canvas.height = height;
  const ctx = canvas.getContext("2d");
  if (!ctx) return; /* The equivalent bucket table remains available without Canvas. */
  ctx.clearRect(0, 0, width, height);

  if (!buckets || buckets.length === 0) {
    ctx.fillStyle = "#888";
    ctx.fillText(t("log_no_entries"), pad, height / 2);
    return;
  }

  const means = buckets.map((b) => (b && b.count > 0 && Number.isFinite(b.mean) ? b.mean : null));
  const vals = means.filter((v) => v != null);
  const lo = vals.length ? Math.min.apply(null, vals) : 0;
  const hi = vals.length ? Math.max.apply(null, vals) : 1;
  const span = (hi - lo) || 1;

  const innerW = width - pad * 2;
  const innerH = height - pad * 2;
  const step = buckets.length > 1 ? innerW / (buckets.length - 1) : 0;

  const timed = buckets.length > 1 && buckets.every(b => Number.isSafeInteger(b.t)) && buckets[buckets.length - 1].t > buckets[0].t;
  const x = (i) => timed ? pad + innerW * (buckets[i].t - buckets[0].t) / (buckets[buckets.length - 1].t - buckets[0].t) :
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

  /* Mean line with breaks where a bucket has no data. */
  let last = null;
  ctx.strokeStyle = "#2684ff";
  ctx.lineWidth = 2;
  ctx.beginPath();
  for (let i = 0; i < buckets.length; i++) {
    const v = means[i];
    if (v == null) {
      last = null;
      continue;
    }
    const px = x(i);
    const py = y(v);
    if (last == null || (bucketSec > 0 && buckets[i].t - buckets[last].t !== bucketSec)) {
      ctx.moveTo(px, py);
    } else {
      ctx.lineTo(px, py);
    }
    last = i;
  }
  ctx.stroke();

  /* Points. */
  ctx.fillStyle = "#2684ff";
  for (let i = 0; i < buckets.length; i++) {
    const v = means[i];
    if (v == null) {
      continue;
    }
    ctx.beginPath();
    ctx.arc(x(i), y(v), 3, 0, Math.PI * 2);
    ctx.fill();
  }
}
