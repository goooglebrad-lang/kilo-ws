/* Retained scalar samples and canonical fault events are separate views. */
let logsChannel = "any";
let logsView = "samples";
let logsDispose = () => {};
const LOGS_CHANNELS = ["any", "telemetry", "event", "checkrun", "watering"];
const LOGS_MAX_ENTRIES = 200;
const LOGS_MAX_PAGES = 10;
const LOGS_EVENT_LIMIT = 20;
const LOGS_MAX_EVENTS = 200;
const LOGS_MAX_EVENT_PAGES = 10;
const LOGS_EVENT_TYPES = ["fault_raised", "fault_cleared", "fault_acknowledged",
  "operation_admitted", "operation_started", "operation_terminal",
  "config_committed", "config_reset"];
const LOGS_EVENT_SEVERITIES = ["unknown", "info", "warning", "error", "critical"];
const LOGS_EVENT_SOURCES = ["wc", "pc", "vc", "owner"];
const LOGS_EVENT_TIME_BASIS = "owner_monotonic_us_not_utc";

function leaveLogs() {
  logsDispose();
  logsDispose = () => {};
}

function logsUint(value, zero = true) {
  return typeof value === "string" && /^(0|[1-9][0-9]*)$/.test(value) &&
    (zero || value !== "0") && (value.length < 20 ||
      (value.length === 20 && value <= "18446744073709551615"));
}

function logsInt(value) {
  if (typeof value !== "string") return false;
  const negative = value[0] === "-";
  const digits = negative ? value.slice(1) : value;
  return /^(0|[1-9][0-9]*)$/.test(digits) &&
    (negative ? digits.length < 19 ||
      (digits.length === 19 && digits <= "9223372036854775808") : logsUint(digits));
}

function logsU32(value) {
  return logsUint(value, false) && (value.length < 10 ||
    (value.length === 10 && value <= "4294967295"));
}

function logsIdLess(a, b) {
  return a.length < b.length || (a.length === b.length && a < b);
}

function logsEventMalformed() {
  const error = new Error("canonical event envelope");
  error.malformed = true;
  return error;
}

function logsValidEvent(event) {
  if (!event || typeof event !== "object" || Array.isArray(event)) return false;
  if (!logsUint(event.event_id)) return false;
  if (!LOGS_EVENT_TYPES.includes(event.event_type)) return false;
  if (!LOGS_EVENT_SEVERITIES.includes(event.severity)) return false;
  if (!LOGS_EVENT_SOURCES.includes(event.source)) return false;
  if (event.source === "wc" || event.source === "owner") {
    if (Object.prototype.hasOwnProperty.call(event, "serial")) return false;
  } else if (!logsU32(event.serial)) {
    return false;
  }
  if (typeof event.code !== "string" || event.code.length < 1 || event.code.length > 32) return false;
  if (!logsInt(event.time_us)) return false;
  if (event.time_basis !== LOGS_EVENT_TIME_BASIS) return false;
  /* Links are optional for compatibility; when present they must be exact. */
  if (Object.prototype.hasOwnProperty.call(event, "link")) {
    const expected = event.event_type.startsWith("operation_") ? "operation"
      : event.event_type.startsWith("config_") ? "revision" : null;
    if (event.link === null) {
      if (event.link_kind !== undefined && event.link_kind !== null) return false;
      if (expected !== null) return false;
    } else if (!logsUint(event.link, false) || event.link_kind !== expected) {
      return false;
    }
  }
  return true;
}

function logsValidateEventPage(data, pageCursor, seen) {
  if (!data || typeof data !== "object" || Array.isArray(data)) throw logsEventMalformed();
  if (!Array.isArray(data.entries) || data.entries.length > LOGS_EVENT_LIMIT ||
      !Number.isInteger(data.retained) || data.retained < 0 ||
      typeof data.truncated !== "boolean" || data.complete !== false ||
      !Object.prototype.hasOwnProperty.call(data, "next_cursor")) {
    throw logsEventMalformed();
  }
  const next = data.next_cursor;
  if (next !== null &&
      (!logsUint(next, false) || (pageCursor !== null && !logsIdLess(next, pageCursor)))) {
    throw logsEventMalformed();
  }
  if (next !== null && data.entries.length === 0) throw logsEventMalformed();
  const local = new Set();
  let previous = null;
  for (const event of data.entries) {
    if (!logsValidEvent(event) || local.has(event.event_id) || seen.has(event.event_id)) {
      throw logsEventMalformed();
    }
    if ((pageCursor !== null && !logsIdLess(event.event_id, pageCursor)) ||
        (previous !== null && !logsIdLess(event.event_id, previous))) throw logsEventMalformed();
    local.add(event.event_id);
    previous = event.event_id;
  }
  if (next !== null && next !== data.entries[data.entries.length - 1].event_id) {
    throw logsEventMalformed();
  }
}

function renderCanonicalEventList(el, entries, opts) {
  const nextCursor = opts && opts.nextCursor;
  const onMore = opts && opts.onMore;

  el.innerHTML = "";

  const title = document.createElement("h3");
  title.textContent = t("log_events_title");
  el.appendChild(title);

  const notice = document.createElement("p");
  notice.textContent = t("log_events_notice");
  el.appendChild(notice);

  /* Severity is evidence from the source, never inferred from code names. */
  const severityNote = document.createElement("p");
  severityNote.textContent = t("log_events_severity_note");
  el.appendChild(severityNote);

  const basis = document.createElement("p");
  basis.textContent = t("log_events_time_basis_note");
  el.appendChild(basis);

  const count = document.createElement("p");
  count.textContent = t("log_events_loaded_count") + ": " + String(entries.length);
  el.appendChild(count);

  const meta = document.createElement("p");
  meta.textContent = t("log_events_retained") + ": " + String(opts.retained) + " \u00b7 " +
    t("log_events_truncated") + ": " + String(opts.truncated) + " \u00b7 " +
    t("log_events_complete") + ": " + String(opts.complete);
  el.appendChild(meta);

  const wrap = document.createElement("div");
  wrap.className = "scroll";
  const table = document.createElement("table");
  const thead = document.createElement("thead");
  const hr = document.createElement("tr");
  for (const key of ["log_events_event_id", "log_events_event_type", "log_events_severity",
    "log_events_source", "log_events_serial", "log_events_code", "log_events_link",
    "log_events_time", "log_events_time_basis"]) {
    const th = document.createElement("th");
    th.textContent = t(key);
    hr.appendChild(th);
  }
  thead.appendChild(hr);
  table.appendChild(thead);

  const tbody = document.createElement("tbody");
  if (!entries || entries.length === 0) {
    const tr = document.createElement("tr");
    const td = document.createElement("td");
    td.colSpan = 9;
    td.textContent = t("log_events_empty");
    tr.appendChild(td);
    tbody.appendChild(tr);
  } else {
    for (const event of entries) tbody.appendChild(logsEventRow(event));
  }
  table.appendChild(tbody);
  wrap.appendChild(table);
  el.appendChild(wrap);

  if (nextCursor != null && onMore) {
    const more = document.createElement("button");
    more.type = "button";
    more.className = "show-more";
    more.textContent = t("log_show_more");
    more.addEventListener("click", onMore);
    el.appendChild(more);
  }
}

function logsEventRow(event) {
  const tr = document.createElement("tr");
  tr.appendChild(tdText(event.event_id));
  tr.appendChild(tdText(event.event_type));
  tr.appendChild(tdText(event.severity));
  tr.appendChild(tdText(event.source));
  tr.appendChild(tdText(event.serial == null ? "\u2014" : event.serial));
  tr.appendChild(tdText(event.code));
  tr.appendChild(tdText(event.link === null || event.link === undefined ? "\u2014"
    : event.link_kind + " " + event.link));
  tr.appendChild(tdText(event.time_us));
  tr.appendChild(tdText(event.time_basis));
  return tr;
}

function logsEventError(error) {
  if (error && error.status === 400) return t("log_events_error_bad_request");
  if (error && error.status === 503) return t("log_events_error_unavailable");
  if (error && error.malformed) return t("log_events_error_malformed");
  return t("log_events_error_unavailable");
}

function loadLogs() {
  leaveLogs();
  const el = document.getElementById("logs-list");
  el.innerHTML = "";
  const events = logsView === "events";
  let disposed = false, suspended = false, busy = false, cancelRead = null;
  let stale = !snapshotFresh();
  let entries = [], cursor = null, loaded = false, pages = 0;
  let retained = 0, truncated = false, complete = false;
  const seen = new Set();
  const current = () => !disposed && !suspended && window.location.hash === "#logs" &&
    !document.hidden && !document.getElementById("logs").hidden;
  const refresh = document.createElement("button");
  refresh.type = "button";
  refresh.textContent = t("diagnostics_refresh");
  const available = () => current() && snapshotFresh();
  const reload = () => { if (available() && !busy) return readPage(null, true); };
  refresh.addEventListener("click", reload);
  el.appendChild(refresh);
  const views = document.createElement("div");
  views.className = "view-switch";
  views.setAttribute("role", "group");
  const eventsButton = document.createElement("button");
  eventsButton.type = "button";
  eventsButton.textContent = t("log_view_events");
  eventsButton.setAttribute("aria-pressed", String(events));
  const samplesButton = document.createElement("button");
  samplesButton.type = "button";
  samplesButton.textContent = t("log_view_samples");
  samplesButton.setAttribute("aria-pressed", String(!events));
  const switchView = view => {
    if (!available() || stale || logsView === view) return;
    logsView = view;
    return loadLogs();
  };
  const onEvents = () => switchView("events");
  const onSamples = () => switchView("samples");
  eventsButton.addEventListener("click", onEvents);
  samplesButton.addEventListener("click", onSamples);
  views.appendChild(eventsButton);
  views.appendChild(samplesButton);
  el.appendChild(views);
  const historyLink = document.createElement("a");
  historyLink.href = "#history";
  historyLink.textContent = t("log_history_operations");
  el.appendChild(historyLink);
  let picker = null, pickerChange = null;
  if (!events) {
    const select = document.createElement("label");
    select.className = "field";
    const label = document.createElement("span");
    label.textContent = t("log_channel") + ":";
    select.appendChild(label);
    picker = document.createElement("select");
    picker.setAttribute("aria-label", t("log_channel"));
    for (const channel of LOGS_CHANNELS) {
      const option = document.createElement("option");
      option.value = channel;
      option.textContent = channel;
      picker.appendChild(option);
    }
    picker.value = logsChannel;
    const change = () => {
      if (!available() || stale || !LOGS_CHANNELS.includes(picker.value)) return;
      logsChannel = picker.value;
      loadLogs();
    };
    picker.addEventListener("change", change);
    select.appendChild(picker);
    el.appendChild(select);
    pickerChange = change;
  }
  const results = document.createElement("div");
  const staleNotice = document.createElement("p");
  staleNotice.setAttribute("role", "status");
  el.appendChild(staleNotice);
  el.appendChild(results);
  const notice = document.createElement("p");
  notice.setAttribute("role", "status");
  el.appendChild(notice);
  const render = () => {
    if (!current()) return;
    if (loaded) {
      if (events) {
        renderCanonicalEventList(results, entries, {
          nextCursor: entries.length < LOGS_MAX_EVENTS && pages < LOGS_MAX_EVENT_PAGES ? cursor : null,
          onMore: () => readPage(cursor),
          retained, truncated, complete,
        });
      } else {
        renderLogList(results, entries, {
          nextCursor: entries.length < LOGS_MAX_ENTRIES && pages < LOGS_MAX_PAGES ? cursor : null,
          onMore: () => readPage(cursor),
        });
        const samplesNote = document.createElement("p");
        samplesNote.textContent = t("log_samples_notice");
        results.appendChild(samplesNote);
      }
    }
    updateControls();
  };
  const updateControls = () => {
    const online = available();
    staleNotice.textContent = stale || !online ? t("log_stale") : "";
    for (const button of results.querySelectorAll("button")) button.disabled = busy || stale || !online;
    refresh.disabled = busy || !online;
    eventsButton.disabled = samplesButton.disabled = stale || !online;
    if (picker) picker.disabled = stale || !online;
  };
  const readPage = async (pageCursor, restarting = false) => {
    if (!available() || (stale && !restarting) || busy) return;
    if (!restarting && loaded && (events
      ? pageCursor === null || entries.length >= LOGS_MAX_EVENTS || pages >= LOGS_MAX_EVENT_PAGES
      : pageCursor === null || entries.length >= LOGS_MAX_ENTRIES || pages >= LOGS_MAX_PAGES)) return;
    busy = true;
    notice.textContent = events && !loaded ? t("log_events_loading") : "";
    render();
    const controller = new AbortController();
    let deadline, rejectRead;
    const cancelled = new Promise((resolve, reject) => { rejectRead = reject; });
    const cancel = () => { controller.abort(); rejectRead(new Error("unavailable")); };
    cancelRead = cancel;
    deadline = setTimeout(cancel, 3000);
    try {
      const path = events
        ? "/history/events?limit=" + LOGS_EVENT_LIMIT +
          (pageCursor !== null ? "&cursor=" + pageCursor : "")
        : "/history/logs?channel=" + logsChannel + "&limit=20" +
          (pageCursor !== null ? "&cursor=" + pageCursor : "");
      const data = await Promise.race([getJson(path, { signal: controller.signal }), cancelled]);
      if (!available() || controller.signal.aborted) return;
      if (events) {
        logsValidateEventPage(data, pageCursor, restarting ? new Set() : seen);
        if (restarting) { entries = []; pages = 0; seen.clear(); }
        for (const event of data.entries) seen.add(event.event_id);
        entries = entries.concat(data.entries);
        cursor = data.next_cursor;
        retained = data.retained;
        truncated = data.truncated;
        complete = data.complete;
      } else {
        if (!data || !Array.isArray(data.entries) || data.entries.length > 20 ||
            !data.entries.every(entry => entry && typeof entry === "object" && !Array.isArray(entry)) ||
            (data.next_cursor !== null && (!Number.isInteger(data.next_cursor) || data.next_cursor < 0 ||
              data.next_cursor > 0xffffffff || data.next_cursor <= (pageCursor === null ? 0 : pageCursor)))) {
          throw new Error("history envelope");
        }
        if (restarting) { entries = []; pages = 0; }
        entries = entries.concat(data.entries);
        cursor = data.next_cursor;
      }
      loaded = true;
      stale = false;
      notice.textContent = "";
      ++pages;
      if (cursor !== null && (events
        ? entries.length >= LOGS_MAX_EVENTS || pages >= LOGS_MAX_EVENT_PAGES
        : entries.length >= LOGS_MAX_ENTRIES || pages >= LOGS_MAX_PAGES)) {
        notice.textContent = events
          ? t("log_events_more_bounded") + " (" + LOGS_MAX_EVENT_PAGES + " pages / " +
            LOGS_MAX_EVENTS + " events)"
          : t("log_show_more") + ": " + t("status_unavailable") +
            " (limit: " + LOGS_MAX_PAGES + " pages / " + LOGS_MAX_ENTRIES + " samples)";
      }
    } catch (error) {
      if (restarting && loaded) stale = true;
      if (available()) notice.textContent = events ? logsEventError(error) : t("status_unavailable");
    } finally {
      clearTimeout(deadline);
      if (cancelRead === cancel) cancelRead = null;
      busy = false;
      render();
    }
  };
  // Keep lifecycle ownership here rather than changing the shared router.
  const routeChange = () => { if (window.location.hash !== "#logs") leaveLogs(); };
  const freshness = () => {
    if (!available()) {
      stale = true;
      if (cancelRead) cancelRead();
    }
    updateControls();
  };
  const visibility = () => {
    freshness();
  };
  const pagehide = event => {
    if (!event.persisted) return leaveLogs();
    suspended = true;
    stale = true;
    if (cancelRead) cancelRead();
    updateControls();
  };
  const pageshow = event => {
    if (!event.persisted || disposed || !suspended) return;
    if (window.location.hash !== "#logs" || document.getElementById("logs").hidden) return leaveLogs();
    suspended = false;
    updateControls();
  };
  const unsubscribe = subscribe(freshness);
  window.addEventListener("hashchange", routeChange);
  window.addEventListener("pagehide", pagehide);
  window.addEventListener("pageshow", pageshow);
  document.addEventListener("visibilitychange", visibility);
  logsDispose = () => {
    disposed = true;
    unsubscribe();
    if (cancelRead) cancelRead();
    if (picker) picker.removeEventListener("change", pickerChange);
    refresh.removeEventListener("click", reload);
    eventsButton.removeEventListener("click", onEvents);
    samplesButton.removeEventListener("click", onSamples);
    window.removeEventListener("hashchange", routeChange);
    window.removeEventListener("pagehide", pagehide);
    window.removeEventListener("pageshow", pageshow);
    document.removeEventListener("visibilitychange", visibility);
  };
  updateControls();
  return readPage(null);
}
