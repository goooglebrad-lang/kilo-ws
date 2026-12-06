/* History section: telemetry chart, log paging, CSV/JSON export. */

let historyChannel = "any";
let historyCursor = null;
let historyLogs = [];
let historyCanvas = null;
let historyChartStatus = null, historyBucketEl = null;
let historyChartGeneration = 0, historyChartController = null;
let historyLogEl = null;
let historyUsageEl = null;
let historyJournalEl = null;
let historyLoadGeneration = 0;
let stopHistory = () => {};
let historyUsageGeneration = 0, historyUsageController = null;

function cancelHistoryUsage() {
  ++historyUsageGeneration;
  if (historyUsageController) historyUsageController.abort();
  historyUsageController = null;
}

function cancelHistoryChart() {
  ++historyChartGeneration;
  if (historyChartController) historyChartController.abort();
  historyChartController = null;
}

function leaveHistory() {
  ++historyLoadGeneration;
  cancelHistoryChart();
  cancelHistoryUsage();
  stopHistory();
  stopHistory = () => {};
}

async function loadHistory() {
  const generation = ++historyLoadGeneration;
  cancelHistoryChart();
  cancelHistoryUsage();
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
  const phases = ["Validating", "Persisting", "Queued", "Preparing", "Opening", "Starting", "Delivering",
    "Stopping", "Isolating", "Finalizing", "Terminal"];
  const outcomes = ["Pending", "Success (recorded)", "Cancelled", "Failed", "Uncertain"];
  const triggers = ["Schedule", "Moisture", "Manual", "Maintenance", "Self-test", "Update"];
  const list = document.createElement("dl"); list.className = "debug-dl";
  for (const [label, value] of [["Store authority", data.authority], ["Operation ID", data.id], ["Zone ID", data.zone_id],
    [t("history_effective_revision"), data.effective_revision], ["Trigger", triggers[data.trigger]],
    ["Recorded phase / outcome", phases[data.phase] + " / " + outcomes[data.outcome]],
    [t("history_recorded_rejection"), t("history_rejection_" + data.rejection)],
    [t("history_isolation_quality"), t("history_isolation_" + data.isolation_quality)],
    ["Requested", quantity(data.requested_ul)], ["Reserved", quantity(data.reserved_ul)],
    ["Common meter", quantity(data.common_meter_ul)], ["Estimated destination", quantity(data.estimated_destination_ul)],
    ["Uncertain", quantity(data.uncertain_ul)], ["Accepted (monotonic us)", data.accepted_us ?? t("history_owner_unknown")],
    ["Started (monotonic us)", data.started_us ?? t("history_owner_unknown")],
    ["Finished (monotonic us)", data.finished_us ?? t("history_owner_unknown")],
    ["Admission diagnostics ready", String(data.ready)], ["Durable backing", String(data.durable)]]) {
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
  const csv = document.createElement("button"), json = document.createElement("button");
  csv.type = json.type = "button";
  csv.textContent = t("history_owner_prepare_csv"); json.textContent = t("history_owner_prepare_json");
  panel.appendChild(csv); panel.appendChild(json);
  const download = document.createElement("a"); download.hidden = true;
  download.textContent = t("history_owner_download"); panel.appendChild(download);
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
  let sequence = 0, rows = [], generation = null, authority = null, total = 0, next = null, highwater = null;
  let exportController = null, exportUrl = null;
  let lookupSequence = 0, lookupController = null;
  function clearLookup() {
    ++lookupSequence;
    if (lookupController) lookupController.abort();
    lookupController = null;
    lookupResult.innerHTML = ""; lookupResult.textContent = ""; lookupNotice.textContent = "";
    lookupButton.disabled = false;
  }
  function discardExport() {
    if (exportController) exportController.abort();
    exportController = null;
    if (exportUrl) URL.revokeObjectURL(exportUrl);
    exportUrl = null; download.hidden = true; download.removeAttribute("href");
  }
  stopHistory = () => { ++sequence; discardExport(); clearLookup(); };
  const current = token => loadGeneration === historyLoadGeneration && token === sequence;
  const quantity = value => value === null ? t("history_owner_unknown") : value + " uL";
  const phases = ["Validating", "Persisting", "Queued", "Preparing", "Opening", "Starting", "Delivering",
    "Stopping", "Isolating", "Finalizing", "Terminal"];
  const outcomes = ["Pending", "Success (recorded)", "Cancelled", "Failed", "Uncertain"];
  const triggers = ["Schedule", "Moisture", "Manual", "Maintenance", "Self-test", "Update"];
  function renderRows() {
    tableRoot.innerHTML = "";
    const table = document.createElement("table"), head = document.createElement("thead"), header = document.createElement("tr");
    for (const label of ["Operation ID", "Zone ID", "Trigger", "Recorded phase / outcome",
      t("history_recorded_rejection"), t("history_effective_revision"), t("history_isolation_quality"), "Requested (uL)",
      "Reserved (uL)", "Common meter (uL)", "Estimated destination (uL)", "Uncertain (uL)"]) {
      const th = document.createElement("th"); th.textContent = label; header.appendChild(th);
    }
    head.appendChild(header); table.appendChild(head);
    const body = document.createElement("tbody");
    for (const entry of rows) {
      const tr = document.createElement("tr");
      tr.setAttribute("title", "Monotonic timestamps only: accepted=" + (entry.accepted_us ?? "unknown") +
        ", started=" + (entry.started_us ?? "unknown") + ", finished=" + (entry.finished_us ?? "unknown"));
      for (const value of [entry.id, entry.zone_id, triggers[entry.trigger],
        phases[entry.phase] + " / " + outcomes[entry.outcome], t("history_rejection_" + entry.rejection),
        entry.effective_revision, t("history_isolation_" + entry.isolation_quality), quantity(entry.requested_ul), quantity(entry.reserved_ul),
        quantity(entry.common_meter_ul), quantity(entry.estimated_destination_ul), quantity(entry.uncertain_ul)]) {
        const td = document.createElement("td"); td.textContent = value; tr.appendChild(td);
      }
      body.appendChild(tr);
    }
    table.appendChild(body); tableRoot.appendChild(table);
  }
  function validate(page, offset, pinned, preceding = rows, pin = { generation, authority, total, highwater }) {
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
      throw new Error("Invalid or changed owner history snapshot");
    let previous = offset && preceding.length ? preceding[preceding.length - 1].id : null;
    for (const entry of page.entries) {
      if (!historyRecordValid(entry) ||
          (previous && !historyIdLess(entry.id, previous)) || historyIdLess(page.retained_highwater_id, entry.id))
        throw new Error("Invalid owner operation record");
      previous = entry.id;
    }
    if (!offset && page.entries.length && page.entries[0].id !== page.retained_highwater_id)
      throw new Error("Invalid retained high-water mark");
    if (!page.total_projected && page.retained_highwater_id !== "0") throw new Error("Invalid empty history");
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
    if (!current(token)) return;
    discardExport();
    refresh.disabled = more.disabled = csv.disabled = json.disabled = true;
    try {
      const page = await ownerHistoryRequest("/operations/history?offset=" + offset +
        (offset ? "&generation=" + generation : ""));
      if (!current(token)) return;
      validate(page, offset, offset > 0);
      rows = offset ? rows.concat(page.entries) : page.entries;
      generation = page.generation; authority = page.authority; total = page.total_projected; next = page.next_offset;
      highwater = page.retained_highwater_id;
      renderRows(); notice.textContent = rows.length + " / " + total + " " + t("history_owner_count");
    } catch (e) {
      if (!current(token)) return;
      rows = []; generation = authority = highwater = null; next = null; renderRows();
      budgetRoot.textContent = t("history_owner_unavailable");
      notice.textContent = e.status === 409 ? t("history_owner_changed") : t("history_owner_unavailable") + ": " + e.message;
    } finally { if (current(token)) {
      refresh.disabled = false; more.disabled = next === null; csv.disabled = json.disabled = generation === null;
    } }
  }
  async function prepareExport(format) {
    if (!current(sequence) || csv.disabled || json.disabled || !generation) return;
    discardExport();
    const token = ++sequence, controller = new AbortController();
    exportController = controller;
    const pin = { generation, authority, total, highwater }, exported = [];
    refresh.disabled = false; more.disabled = csv.disabled = json.disabled = true;
    notice.textContent = t("history_owner_export_loading");
    try {
      let offset = 0;
      do {
        const page = await ownerHistoryRequest("/operations/history?offset=" + offset +
          "&generation=" + pin.generation, controller.signal);
        if (!current(token) || controller.signal.aborted) return;
        validate(page, offset, true, exported, pin);
        exported.push(...page.entries);
        offset = page.next_offset;
      } while (offset !== null);
      const fields = ["id", "zone_id", "trigger", "phase", "outcome", "rejection", "effective_revision", "isolation_quality", "requested_ul", "reserved_ul",
        "common_meter_ul", "estimated_destination_ul", "uncertain_ul", "accepted_us", "started_us", "finished_us"];
      const entries = exported.map(entry => Object.fromEntries(fields.map(key => [key, entry[key]])));
      const metadata = { schema: "irr.owner.recent-operations.export.v1", source: "owner",
        coverage: "recent_owner_projection", complete_history: false, authority: pin.authority,
        generation: pin.generation, retained_highwater_id: pin.highwater, total_projected: pin.total,
        exported_count: entries.length, time_basis: "per_operation_monotonic_us_not_utc", volume_unit: "uL",
        measurement_scope: "common_meter_not_destination_receipt",
        isolation_scope: "recorded_evidence_not_live_safety_guarantee",
        electrical_evidence_scope: "not_hydraulic_isolation_or_mechanical_closure" };
      const cell = value => value === null ? "" : '"' + String(value).replace(/"/g, '""') + '"';
      const body = format === "json" ? JSON.stringify({ ...metadata, entries }, null, 2) + "\n" :
        Object.entries(metadata).map(([key, value]) => ["# " + key, value].map(cell).join(",")).join("\r\n") +
        "\r\n\r\n" + fields.map(cell).join(",") + "\r\n" +
        entries.map(entry => fields.map(key => cell(entry[key])).join(",") + "\r\n").join("");
      if (!current(token) || controller.signal.aborted) return;
      exportUrl = URL.createObjectURL(new Blob([body], { type: format === "json" ? "application/json" : "text/csv;charset=utf-8" }));
      download.href = exportUrl;
      download.download = "recent-owner-operations-" + pin.authority + "-" + pin.generation + "." + format;
      download.hidden = false;
      notice.textContent = entries.length + " " + t("history_owner_export_ready");
      loadBudget(token);
    } catch (e) {
      if (!current(token) || controller.signal.aborted) return;
      discardExport();
      rows = []; generation = authority = highwater = null; next = null; renderRows();
      budgetRoot.textContent = t("history_owner_unavailable");
      notice.textContent = e.status === 409 ? t("history_owner_changed") : t("history_owner_unavailable") + ": " + e.message;
    } finally {
      if (current(token)) {
        exportController = null; more.disabled = next === null; csv.disabled = json.disabled = generation === null;
      }
    }
  }
  async function refreshAll() {
    if (loadGeneration !== historyLoadGeneration) return;
    const token = ++sequence;
    clearLookup();
    discardExport();
    rows = []; generation = authority = highwater = null; next = null; renderRows();
    notice.textContent = t("history_owner_loading");
    budgetRoot.innerHTML = ""; budgetRoot.textContent = t("history_owner_loading");
    await loadPage(0, token);
    if (current(token) && authority) await loadBudget(token);
  }
  refresh.addEventListener("click", refreshAll);
  more.addEventListener("click", () => next !== null && loadPage(next, sequence));
  csv.addEventListener("click", () => prepareExport("csv"));
  json.addEventListener("click", () => prepareExport("json"));
  lookupForm.addEventListener("submit", event => { event.preventDefault(); return lookupOperation(); });
  lookupInput.addEventListener("input", clearLookup); lookupInput.addEventListener("change", clearLookup);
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
  canvas.setAttribute("aria-describedby", "history-chart-status");
  chartPanel.appendChild(canvas);
  historyChartStatus = document.createElement("p");
  historyChartStatus.id = "history-chart-status";
  historyChartStatus.setAttribute("role", "status");
  chartPanel.appendChild(historyChartStatus);
  historyBucketEl = document.createElement("div");
  historyBucketEl.className = "scroll";
  chartPanel.appendChild(historyBucketEl);
  el.appendChild(chartPanel);
  historyCanvas = canvas;

  form.addEventListener("submit", (ev) => {
    ev.preventDefault();
    return loadChart(Number(start.input.value),
      Number(end.input.value),
      Number(bucket.input.value),
      device.input.value.trim(),
      sensor.input.value.trim());
  });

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
  cancelHistoryChart();
  const token = historyChartGeneration, generation = historyLoadGeneration;
  const canvas = historyCanvas, status = historyChartStatus, tableRoot = historyBucketEl;
  const current = () => token === historyChartGeneration && generation === historyLoadGeneration;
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
  tableRoot.innerHTML = "";
  canvas.hidden = true;
  status.textContent = "Loading telemetry buckets...";
  try {
    if (![start, end, bucket].every(Number.isSafeInteger) || end <= start || bucket <= 0 ||
        !Number.isSafeInteger(end - start) || Boolean(device) !== Boolean(sensor))
      throw new Error("Use safe-integer epoch bounds, an end after start, a positive bucket, and both device and sensor or neither.");
    const controller = new AbortController(); historyChartController = controller;
    const data = await ownerHistoryRequest(q, controller.signal);
    if (!current() || controller.signal.aborted) return;
    const uint = value => Number.isSafeInteger(value) && value >= 0;
    if (!data || data.bucket_sec !== bucket || !Array.isArray(data.buckets) || data.buckets.length > (device ? 64 : 16) ||
        (data.uncertain !== undefined && !uint(data.uncertain)) ||
        (device ? data.device !== device || data.sensor !== sensor : data.device !== undefined || data.sensor !== undefined))
      throw new Error("Invalid or mismatched telemetry evidence");
    let previous = null;
    for (const b of data.buckets) {
      if (!b || !Number.isSafeInteger(b.t) || b.t < start || b.t >= end || (b.t - start) % bucket !== 0 ||
          (previous !== null && b.t <= previous) || !uint(b.count) || !uint(b.gaps) ||
          (b.count > 0 && (![b.min, b.max, b.mean].every(Number.isSafeInteger) || b.min > b.mean || b.mean > b.max)))
        throw new Error("Invalid or unsafe telemetry bucket");
      previous = b.t;
    }
    renderHistoryBuckets(tableRoot, data);
    const samples = data.buckets.some(b => b.count > 0);
    status.textContent = (samples ? "Telemetry query succeeded. " : "No measured samples in the returned buckets. ") +
      "Returned buckets only; complete range coverage and units are not supplied. " +
      "Uncertain-time samples: " + (data.uncertain ?? "Unknown") + ". " +
      (device ? "Series: " + device + " / " + sensor + ". Reported gaps do not establish completeness." :
        "Scalar channel; values may mix sources and are not a single identified sensor series.");
    renderChart(canvas, data.buckets, bucket);
    canvas.hidden = !samples;
  } catch (e) {
    if (current()) {
      canvas.hidden = true;
      tableRoot.innerHTML = "";
      status.textContent = "Telemetry query unavailable; this is not evidence of empty data: " + e.message;
    }
  } finally {
    if (current()) historyChartController = null;
  }
}

function renderHistoryBuckets(el, data) {
  const table = document.createElement("table"), caption = document.createElement("caption");
  caption.textContent = "Telemetry buckets (equivalent chart data; units not supplied)";
  table.appendChild(caption);
  const head = document.createElement("thead"), row = document.createElement("tr");
  for (const label of ["Bucket start (epoch seconds)", "Bucket size (seconds)", "Sample count", "Reported gaps", "Minimum", "Maximum", "Mean"]) {
    const th = document.createElement("th"); th.setAttribute("scope", "col"); th.textContent = label; row.appendChild(th);
  }
  head.appendChild(row); table.appendChild(head);
  const body = document.createElement("tbody");
  for (const b of data.buckets) {
    const tr = document.createElement("tr");
    for (const value of [b.t, data.bucket_sec, b.count, b.gaps,
      ...[b.min, b.max, b.mean].map(v => b.count > 0 ? v : "Unknown (no samples)")]) {
      const td = document.createElement("td"); td.textContent = String(value); tr.appendChild(td);
    }
    body.appendChild(tr);
  }
  table.appendChild(body); el.appendChild(table);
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
  const note = document.createElement("p"); note.textContent = t("history_usage_coverage_note"); el.appendChild(note);
  const evidence = document.createElement("dl"); evidence.className = "debug-dl";
  const coverage = data.coverage;
  for (const [label, value] of [
    ["UTC range [start,end)", (data.range.start ?? "unbounded") + " / " + (data.range.end ?? "unbounded")],
    ["Range applied", String(data.range.applied)], ["Source policy", coverage.source_policy],
    ["Complete history", String(coverage.complete)], ["Retained records / capacity", coverage.retained_count + " / " + coverage.capacity],
    ["Evictions", coverage.evictions], ["Recorded gaps", coverage.gaps], ["Unreadable records", coverage.unreadable_count],
    ["Retained watering scalars", coverage.watering_count], ["Unknown-time scalars (whole retained source)", coverage.unknown_time_count],
    ["Unknown-time policy", coverage.unknown_time_policy], ["Invalid samples (whole retained source)", coverage.invalid_sample_count]]) {
    const key = document.createElement("dt"), val = document.createElement("dd");
    key.textContent = label; val.textContent = String(value); evidence.appendChild(key); evidence.appendChild(val);
  }
  el.appendChild(evidence);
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
