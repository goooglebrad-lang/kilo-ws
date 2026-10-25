/* History section: telemetry chart, log paging, CSV/JSON export. */

let historyChannel = "any";
let historyCursor = null;
let historyLogs = [];
let historyCanvas = null;
let historyLogEl = null;
let historyUsageEl = null;

async function loadHistory() {
  renderHistoryShell(document.getElementById("history-content"));
  await loadChart();
  await loadUsage();
  await loadHistoryLogs(null);
}

function renderHistoryShell(el) {
  el.innerHTML = "";

  /* Chart panel. */
  const chartPanel = document.createElement("div");
  chartPanel.className = "panel";
  const chartTitle = document.createElement("h3");
  chartTitle.textContent = t("history_chart");
  chartPanel.appendChild(chartTitle);

  const form = document.createElement("form");
  form.className = "inline-form";
  const start = numberField("start", t("history_start"), "0");
  const end = numberField("end", t("history_end"), "3600");
  const bucket = numberField("bucket", t("history_bucket"), "300");
  const loadBtn = document.createElement("button");
  loadBtn.type = "submit";
  loadBtn.textContent = t("history_load");
  form.appendChild(start);
  form.appendChild(end);
  form.appendChild(bucket);
  form.appendChild(loadBtn);
  chartPanel.appendChild(form);

  const canvas = document.createElement("canvas");
  canvas.className = "chart-canvas";
  canvas.setAttribute("role", "img");
  canvas.setAttribute("aria-label", t("history_chart"));
  chartPanel.appendChild(canvas);
  el.appendChild(chartPanel);
  historyCanvas = canvas;

  form.addEventListener("submit", (ev) => {
    ev.preventDefault();
    loadChart(parseInt(start.input.value, 10),
      parseInt(end.input.value, 10),
      parseInt(bucket.input.value, 10));
  });

  /* Water usage panel. */
  const usagePanel = document.createElement("div");
  usagePanel.className = "panel";
  const usageTitle = document.createElement("h3");
  usageTitle.textContent = t("history_usage");
  usagePanel.appendChild(usageTitle);
  const usageBody = document.createElement("div");
  usagePanel.appendChild(usageBody);
  el.appendChild(usagePanel);
  historyUsageEl = usageBody;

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
}

async function loadChart(start, end, bucket) {
  if (start == null) start = 0;
  if (end == null) end = 3600;
  if (bucket == null) bucket = 300;
  try {
    const data = await getJson("/history/telemetry?start=" + start + "&end=" + end
      + "&bucket=" + bucket);
    renderChart(historyCanvas, data.buckets || []);
  } catch (e) {
    renderChart(historyCanvas, []);
  }
}

async function loadUsage() {
  try {
    const data = await getJson("/history/usage");
    renderUsage(historyUsageEl, data);
  } catch (e) {
    renderUsage(historyUsageEl, null);
  }
}

function renderUsage(el, data) {
  el.innerHTML = "";
  if (!data) {
    const p = document.createElement("p");
    p.textContent = t("status_unavailable");
    el.appendChild(p);
    return;
  }
  const dl = document.createElement("dl");
  dl.className = "debug-dl";
  const total = document.createElement("dt");
  total.textContent = t("usage_total");
  const totalDd = document.createElement("dd");
  totalDd.textContent = data.total_ml + " ml";
  const count = document.createElement("dt");
  count.textContent = t("usage_count");
  const countDd = document.createElement("dd");
  countDd.textContent = data.count;
  const mean = document.createElement("dt");
  mean.textContent = t("usage_mean");
  const meanDd = document.createElement("dd");
  meanDd.textContent = data.mean_ml + " ml";
  dl.appendChild(total); dl.appendChild(totalDd);
  dl.appendChild(count); dl.appendChild(countDd);
  dl.appendChild(mean); dl.appendChild(meanDd);
  el.appendChild(dl);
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

function numberField(id, labelText, value) {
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

function exportLink(format, label) {
  const a = document.createElement("a");
  a.className = "export-link";
  a.href = API + "/history/export?format=" + format;
  a.target = "_blank";
  a.rel = "noopener";
  a.textContent = label;
  return a;
}
