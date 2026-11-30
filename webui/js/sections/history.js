/* History section: telemetry chart, log paging, CSV/JSON export. */

let historyChannel = "any";
let historyCursor = null;
let historyLogs = [];
let historyCanvas = null;
let historyLogEl = null;
let historyUsageEl = null;
let historyJournalEl = null;
let historyLoadGeneration = 0;

async function loadHistory() {
  const generation = ++historyLoadGeneration;
  const root = document.getElementById("history-content");
  root.innerHTML = "";
  try {
    const owner = await ownerHistoryRequest("/config/owner");
    if (generation !== historyLoadGeneration) return;
    if (owner.available === true) {
      await renderOwnerHistory(root, generation);
      return;
    }
    if (owner.available !== false) throw new Error("Owner availability is unknown");
  } catch (e) {
    if (generation === historyLoadGeneration) root.appendChild(errorText(e));
    return;
  }
  renderHistoryShell(root);
  await loadChart();
  await loadUsage();
  await loadJournal();
    await loadHistoryLogs(null);
}

async function ownerHistoryRequest(path) {
  const controller = new AbortController();
  const timer = setTimeout(() => controller.abort(), 5000);
  try { return await apiResult(await fetch(API + path, { signal: controller.signal })); }
  finally { clearTimeout(timer); }
}

function historyUint(value, zero = true) {
  return typeof value === "string" && /^(0|[1-9][0-9]*)$/.test(value) &&
    (zero || value !== "0") && (value.length < 20 ||
      (value.length === 20 && value <= "18446744073709551615"));
}

function historyIdLess(a, b) { return a.length < b.length || (a.length === b.length && a < b); }

async function renderOwnerHistory(root, loadGeneration) {
  const panel = document.createElement("div"); panel.className = "panel";
  const title = document.createElement("h3"); title.textContent = t("history_owner_title"); panel.appendChild(title);
  const coverage = document.createElement("p"); coverage.textContent = t("history_owner_coverage"); panel.appendChild(coverage);
  const refresh = document.createElement("button"); refresh.textContent = t("history_owner_refresh"); refresh.type = "button";
  const more = document.createElement("button"); more.textContent = t("history_owner_more"); more.type = "button"; more.disabled = true;
  panel.appendChild(refresh); panel.appendChild(more);
  const notice = document.createElement("p"); notice.setAttribute("role", "status"); panel.appendChild(notice);
  const tableRoot = document.createElement("div"); tableRoot.className = "scroll"; panel.appendChild(tableRoot);
  const accounting = document.createElement("p"); accounting.textContent = t("history_owner_measurement"); panel.appendChild(accounting);
  const budgetTitle = document.createElement("h3"); budgetTitle.textContent = t("history_owner_budget"); panel.appendChild(budgetTitle);
  const budgetNote = document.createElement("p"); budgetNote.textContent = t("history_owner_budget_note"); panel.appendChild(budgetNote);
  const budgetRoot = document.createElement("div"); panel.appendChild(budgetRoot);
  root.appendChild(panel);
  let sequence = 0, rows = [], generation = null, authority = null, total = 0, next = null;
  const current = token => loadGeneration === historyLoadGeneration && token === sequence;
  const quantity = value => value === null ? t("history_owner_unknown") : value + " uL";
  function renderRows() {
    tableRoot.innerHTML = "";
    const table = document.createElement("table"), head = document.createElement("thead"), header = document.createElement("tr");
    for (const label of ["Operation ID", "Zone ID", "Trigger", "Recorded phase / outcome", "Requested (uL)",
      "Reserved (uL)", "Common meter (uL)", "Estimated destination (uL)", "Uncertain (uL)"]) {
      const th = document.createElement("th"); th.textContent = label; header.appendChild(th);
    }
    head.appendChild(header); table.appendChild(head);
    const body = document.createElement("tbody");
    const phases = ["Validating", "Persisting", "Queued", "Preparing", "Opening", "Starting", "Delivering",
      "Stopping", "Isolating", "Finalizing", "Terminal"];
    const outcomes = ["Pending", "Success (recorded)", "Cancelled", "Failed", "Uncertain"];
    const triggers = ["Schedule", "Moisture", "Manual", "Maintenance", "Self-test", "Update"];
    for (const entry of rows) {
      const tr = document.createElement("tr");
      tr.setAttribute("title", "Monotonic timestamps only: accepted=" + (entry.accepted_us ?? "unknown") +
        ", started=" + (entry.started_us ?? "unknown") + ", finished=" + (entry.finished_us ?? "unknown"));
      for (const value of [entry.id, entry.zone_id, triggers[entry.trigger],
        phases[entry.phase] + " / " + outcomes[entry.outcome], quantity(entry.requested_ul), quantity(entry.reserved_ul),
        quantity(entry.common_meter_ul), quantity(entry.estimated_destination_ul), quantity(entry.uncertain_ul)]) {
        const td = document.createElement("td"); td.textContent = value; tr.appendChild(td);
      }
      body.appendChild(tr);
    }
    table.appendChild(body); tableRoot.appendChild(table);
  }
  function validate(page, offset, pinned) {
    if (!page || page.source !== "owner" || page.read_only !== true || page.complete_history !== false ||
        page.coverage !== "recent_owner_projection" || !/^[0-9a-f]{32}$/.test(page.authority || "") ||
        page.authority === "0".repeat(32) ||
        !/^[0-9a-f]{64}$/.test(page.generation || "") || !Number.isInteger(page.total_projected) ||
        page.total_projected < 0 || page.total_projected > 65535 || page.offset !== offset ||
        !Array.isArray(page.entries) || page.entries.length > 4 || !historyUint(page.retained_highwater_id) ||
        page.entries.length !== Math.min(4, page.total_projected - offset) ||
        page.next_offset !== (offset + page.entries.length < page.total_projected ? offset + page.entries.length : null) ||
        (pinned && (page.generation !== generation || page.authority !== authority || page.total_projected !== total)))
      throw new Error("Invalid or changed owner history snapshot");
    let previous = offset && rows.length ? rows[rows.length - 1].id : null;
    for (const entry of page.entries) {
      if (!entry || !historyUint(entry.id, false) || !historyUint(entry.zone_id, false) ||
          (previous && !historyIdLess(entry.id, previous)) || historyIdLess(page.retained_highwater_id, entry.id) ||
          !Number.isInteger(entry.phase) || entry.phase < 0 || entry.phase > 10 ||
          !Number.isInteger(entry.outcome) || entry.outcome < 0 || entry.outcome > 4 ||
          !Number.isInteger(entry.trigger) || entry.trigger < 0 || entry.trigger > 5 ||
          !historyUint(entry.requested_ul) || !historyUint(entry.reserved_ul) ||
          [entry.common_meter_ul, entry.estimated_destination_ul, entry.uncertain_ul].some(v => v !== null && !historyUint(v)))
        throw new Error("Invalid owner operation record");
      previous = entry.id;
    }
    if (!offset && page.entries.length && page.entries[0].id !== page.retained_highwater_id)
      throw new Error("Invalid retained high-water mark");
    if (!page.total_projected && page.retained_highwater_id !== "0") throw new Error("Invalid empty history");
  }
  async function loadBudget(token) {
    budgetRoot.textContent = t("history_owner_loading");
    try {
      const data = await ownerHistoryRequest("/budget");
      if (!current(token)) return;
      const fields = ["protected_reserve_ul", "capacity_ul", "lifetime_conservative_charge_ul"];
      if (data.source !== "durable_ledger" || data.authority !== authority ||
          typeof data.ready !== "boolean" || typeof data.durable !== "boolean" ||
          fields.some(field => !historyUint(data[field])) ||
          (data.tank_known ? !historyUint(data.inventory_ul) : data.inventory_ul !== null) ||
          typeof data.tank_known !== "boolean" ||
          typeof data.uncertain !== "boolean" || typeof data.lifetime_charge_saturated !== "boolean")
        throw new Error("Shared ledger evidence unavailable");
      budgetRoot.innerHTML = ""; budgetRoot.textContent = "";
      const list = document.createElement("dl");
      for (const [label, value] of [["Ledger ready", String(data.ready)], ["Durable journal", String(data.durable)],
        ["Inventory known", String(data.tank_known)], ["Uncertain", String(data.uncertain)],
        ["Ledger inventory", quantity(data.inventory_ul)], ["Protected reserve", quantity(data.protected_reserve_ul)],
        ["Capacity", quantity(data.capacity_ul)], ["Lifetime conservative charge", quantity(data.lifetime_conservative_charge_ul)],
        ["Charge saturated", String(data.lifetime_charge_saturated)]]) {
        const dt = document.createElement("dt"), dd = document.createElement("dd"); dt.textContent = label; dd.textContent = value;
        list.appendChild(dt); list.appendChild(dd);
      }
      budgetRoot.appendChild(list);
    } catch (e) { if (current(token)) budgetRoot.textContent = t("history_owner_unavailable") + ": " + e.message; }
  }
  async function loadPage(offset, token) {
    refresh.disabled = more.disabled = true;
    try {
      const page = await ownerHistoryRequest("/operations/history?offset=" + offset +
        (offset ? "&generation=" + generation : ""));
      if (!current(token)) return;
      validate(page, offset, offset > 0);
      rows = offset ? rows.concat(page.entries) : page.entries;
      generation = page.generation; authority = page.authority; total = page.total_projected; next = page.next_offset;
      renderRows(); notice.textContent = rows.length + " / " + total + " " + t("history_owner_count");
    } catch (e) {
      if (!current(token)) return;
      rows = []; generation = authority = null; next = null; renderRows();
      budgetRoot.textContent = t("history_owner_unavailable");
      notice.textContent = e.status === 409 ? t("history_owner_changed") : t("history_owner_unavailable") + ": " + e.message;
    } finally { if (current(token)) { refresh.disabled = false; more.disabled = next === null; } }
  }
  async function refreshAll() {
    const token = ++sequence;
    rows = []; generation = authority = null; next = null; renderRows();
    notice.textContent = t("history_owner_loading");
    budgetRoot.innerHTML = ""; budgetRoot.textContent = t("history_owner_loading");
    await loadPage(0, token);
    if (current(token) && authority) await loadBudget(token);
  }
  refresh.addEventListener("click", refreshAll);
  more.addEventListener("click", () => next !== null && loadPage(next, sequence));
  await refreshAll();
}

function renderHistoryShell(el) {
  el.innerHTML = "";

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

  /* Chart panel. */
  const chartPanel = document.createElement("div");
  chartPanel.className = "panel";
  const chartTitle = document.createElement("h3");
  chartTitle.textContent = t("history_chart");
  chartPanel.appendChild(chartTitle);

  const form = document.createElement("form");
  form.className = "inline-form";
  const start = historyNumberField("start", t("history_start"), "0");
  const end = historyNumberField("end", t("history_end"), "3600");
  const bucket = historyNumberField("bucket", t("history_bucket"), "300");
  const device = historyTextField("device", t("sensor_device"), "");
  const sensor = historyTextField("sensor", t("sensor_series"), "");
  const loadBtn = document.createElement("button");
  loadBtn.type = "submit";
  loadBtn.textContent = t("history_load");
  form.appendChild(start);
  form.appendChild(end);
  form.appendChild(bucket);
  form.appendChild(device);
  form.appendChild(sensor);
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
      parseInt(bucket.input.value, 10),
      device.input.value.trim(),
      sensor.input.value.trim());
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

async function loadChart(start, end, bucket, device, sensor) {
  if (start == null) start = 0;
  if (end == null) end = 3600;
  if (bucket == null) bucket = 300;
  let q = "/history/telemetry?start=" + start + "&end=" + end + "&bucket=" + bucket;
  if (device) {
    q += "&device=" + encodeURIComponent(device);
  }
  if (sensor) {
    q += "&sensor=" + encodeURIComponent(sensor);
  }
  try {
    const data = await getJson(q);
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
