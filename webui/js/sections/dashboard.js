/* Dashboard section: Status Card + Debug Panel + Log List. */

let dashboardLogs = [];
let dashboardCursor = null;
let dashboardTelemetryLoad = 0;
let dashboardEnvironmentLoad = 0;
let dashboardBudgetLoad = 0;
let dashboardBudgetExpiry = null;
let dashboardBudgetController = null;
let dashboardLogsLoad = 0;
let dashboardEventsDispose = () => {};
let dashboardEventsCanRetry = () => false;
const dashboardEventPages = new WeakMap();
const DASHBOARD_EVENTS_MAX_AGE_MS = 60000;

function refreshDashboardEventsLocale() {
  const el = document.getElementById("event-list");
  const page = el && dashboardEventPages.get(el);
  if (!page) return;
  if (page.title) page.title.textContent = t("dashboard_recent_events");
  if (page.empty) page.empty.textContent = t("dashboard_events_empty");
  if (page.unavailable) page.unavailable.textContent = t("status_unavailable");
  if (page.basis) page.basis.textContent = t("log_events_time_basis_note");
  if (page.note) page.note.textContent = t("dashboard_events_retained");
  if (page.retry) page.retry.textContent = t("dashboard_events_refresh");
  if (page.marker) page.marker.textContent = t("dashboard_events_last_known");
  for (const row of page.rows || []) {
    const event = row.event;
    const device = typeof event.serial === "string" ? " " + event.source + " " + event.serial : " " + event.source;
    row.item.textContent = event.event_type + device + ": " + event.code + " \u00b7 " + t("log_events_severity") + ": " + event.severity +
      " \u00b7 " + t("log_events_time") + ": " + event.time_us;
  }
}

async function loadDashboard() {
  await Promise.all([loadDashboardStatus(), loadDashboardTelemetry(),
                     loadDashboardEnvironment(), loadDashboardWifi(),
                     loadDashboardLogs(null), loadDashboardEvents()]);
}

async function loadDashboardStatus() {
  // Share request ordering and source-age checks with periodic clock refreshes.
  await refreshStatusClock();
  renderDebugPanel(document.getElementById("debug-panel"), snapshotFresh() ? state.snapshot : null);
  renderStatusCard(document.getElementById("status-card"), state.telemetry,
    state.environment, state.status);
}

async function loadDashboardTelemetry() {
  const generation = ++dashboardTelemetryLoad;
  try {
    const telemetry = await getJson("/telemetry/current");
    if (generation !== dashboardTelemetryLoad) return;
    setState({ telemetry: telemetry, telemetryReceivedAt: performance.now() });
    renderStatusCard(document.getElementById("status-card"), telemetry,
      state.environment, state.status);
  } catch (e) {
    if (generation !== dashboardTelemetryLoad) return;
    setState({ telemetry: null, telemetryReceivedAt: null });
    renderStatusCard(document.getElementById("status-card"), null,
      state.environment, state.status);
  }
}

/* Supported environmental gauges (light/temp) from the first online VC. */
async function loadDashboardEnvironment() {
  const generation = ++dashboardEnvironmentLoad;
  try {
    const devices = await getJson("/telemetry/devices");
    if (generation !== dashboardEnvironmentLoad) return;
    const vcs = (devices && devices.devices) || [];
    const online = vcs.filter((v) => v.online);
    setState({ environment: online.length ? online[0] : null, environmentReceivedAt: performance.now() });
    renderStatusCard(document.getElementById("status-card"), state.telemetry,
      state.environment, state.status);
  } catch (e) {
    if (generation !== dashboardEnvironmentLoad) return;
    setState({ environment: null, environmentReceivedAt: null });
    renderStatusCard(document.getElementById("status-card"), state.telemetry,
      null, state.status);
  }
}

/* Local URL/QR placeholder: shown only when the controller reports a URL. */
async function loadDashboardWifi() {
  const el = document.getElementById("wifi-url");
  if (!el) {
    return;
  }
  try {
    const info = await getJson("/config/network");
    el.innerHTML = "";
    const url = info && typeof info.url === "string" ? info.url : "";
    const valid = /^https?:\/\/[^\s]+$/i.test(url);
    const label = document.createElement("p");
    label.textContent = valid ? t("config_wifi_url") + ": " + url : t("config_wifi_no_url");
    el.appendChild(label);
    const deployment = document.createElement("p");
    deployment.setAttribute("role", "note");
    deployment.textContent = t("config_deployment_local_only");
    el.appendChild(deployment);
    if (valid) {
      const link = document.createElement("code");
      link.className = "local-access-url";
      link.textContent = url;
      el.appendChild(link);
    }
  } catch (e) {
    el.innerHTML = "";
  }
}

/* Qualified shared water budget: spendable is a conservative ledger value,
 * not a LEVEL measurement; absent/unknown stays unavailable. */
function dashboardBudgetCanRefresh() {
  return !dashboardBudgetController && !document.hidden && currentRoute() === "dashboard" &&
    state.connected === true && snapshotFresh();
}

function invalidateDashboardBudget() {
  ++dashboardBudgetLoad;
  const controller = dashboardBudgetController;
  dashboardBudgetController = null;
  if (controller) controller.abort();
  clearTimeout(dashboardBudgetExpiry);
  dashboardBudgetExpiry = null;
  if (state.budget != null || state.budgetReceivedAt != null) {
    setState({ budget: null, budgetReceivedAt: null });
  }
  const card = document.getElementById("status-card");
  if (card) renderStatusCard(card, state.telemetry, state.environment, state.status);
}

async function loadDashboardBudget() {
  if (!dashboardBudgetCanRefresh()) return;
  invalidateDashboardBudget();
  const generation = ++dashboardBudgetLoad;
  const started = performance.now();
  const controller = new AbortController();
  dashboardBudgetController = controller;
  const current = () => generation === dashboardBudgetLoad && !controller.signal.aborted &&
    !document.hidden && currentRoute() === "dashboard" && state.connected === true && snapshotFresh();
  const card = document.getElementById("status-card");
  if (card) renderStatusCard(card, state.telemetry, state.environment, state.status);
  dashboardBudgetExpiry = setTimeout(() => {
    if (generation === dashboardBudgetLoad) invalidateDashboardBudget();
  }, STATUS_MAX_AGE_MS);
  try {
    const budget = await getJson("/budget", { signal: controller.signal });
    if (!current()) { if (generation === dashboardBudgetLoad) invalidateDashboardBudget(); return; }
    const age = performance.now() - started;
    if (!Number.isFinite(started) || !Number.isFinite(age) || age < 0 || age >= STATUS_MAX_AGE_MS ||
        !validBudgetProjection(budget)) { invalidateDashboardBudget(); return; }
    dashboardBudgetController = null;
    setState({ budget: budget, budgetReceivedAt: started });
    if (card) renderStatusCard(card, state.telemetry, state.environment, state.status);
  } catch (e) {
    if (generation === dashboardBudgetLoad) invalidateDashboardBudget();
  }
}

/* Recent canonical fault/operation events; raw scalar samples stay separate. */
async function loadDashboardEvents() {
  dashboardEventsDispose();
  const el = document.getElementById("event-list");
  if (!el) return;
  const markLastKnown = () => {
    const page = dashboardEventPages.get(el);
    if (!page || !page.validated || page.marker) return;
    page.retry = document.createElement("button");
    page.retry.type = "button";
    page.retry.textContent = t("dashboard_events_refresh");
    page.retry.addEventListener("click", () => {
      if (dashboardEventsCanRetry()) loadDashboardEvents();
    });
    el.appendChild(page.retry);
    page.marker = document.createElement("p");
    page.marker.setAttribute("role", "status");
    page.marker.textContent = t("dashboard_events_last_known");
    el.appendChild(page.marker);
  };
  let disposed = false;
  let suspended = false;
  let pending = false;
  let expiry = null;
  let timeout = null;
  const controller = new AbortController();
  const setRetryDisabled = disabled => {
    const page = dashboardEventPages.get(el);
    if (page && page.retry) page.retry.disabled = disabled;
  };
  const dispose = () => {
    disposed = true;
    controller.abort();
    clearTimeout(expiry);
    clearTimeout(timeout);
    window.removeEventListener("hashchange", routeChange);
    window.removeEventListener("pagehide", pagehide);
    window.removeEventListener("pageshow", pageshow);
    document.removeEventListener("visibilitychange", visibility);
    if (dashboardEventsDispose === dispose) dashboardEventsDispose = () => {};
    if (dashboardEventsCanRetry === canRetry) dashboardEventsCanRetry = () => false;
  };
  const onDashboard = () => currentRoute() === "dashboard" && !document.getElementById("dashboard").hidden &&
    document.getElementById("event-list") === el;
  const current = () => {
    if (!disposed && !suspended && document.hidden && onDashboard()) {
      markLastKnown();
      controller.abort();
    }
    return !disposed && !suspended && !controller.signal.aborted && !document.hidden && onDashboard();
  };
  const canRetry = () => !pending && !disposed && !suspended && !document.hidden && onDashboard();
  const routeChange = () => { if (!onDashboard()) dispose(); };
  const visibility = () => {
    if (document.hidden) { if (onDashboard()) markLastKnown(); controller.abort(); }
    else if (!disposed && !onDashboard()) dispose();
    else if (!disposed && !suspended && controller.signal.aborted) loadDashboardEvents();
  };
  const pagehide = event => {
    if (!event.persisted) return dispose();
    suspended = true;
    if (onDashboard()) markLastKnown();
    controller.abort();
  };
  const pageshow = event => {
    if (!event.persisted || disposed) return;
    suspended = false;
    if (!onDashboard()) dispose();
    else if (!document.hidden) loadDashboardEvents();
  };
  dashboardEventsDispose = dispose;
  dashboardEventsCanRetry = canRetry;
  window.addEventListener("hashchange", routeChange);
  window.addEventListener("pagehide", pagehide);
  window.addEventListener("pageshow", pageshow);
  document.addEventListener("visibilitychange", visibility);
  if (!onDashboard()) { dispose(); return; }
  pending = true;
  markLastKnown();
  setRetryDisabled(true);
  if (document.hidden) {
    controller.abort();
    return;
  }
  const started = performance.now();
  const showFailure = () => {
    if (dashboardEventPages.get(el)?.validated) {
      markLastKnown();
      return;
    }
    el.innerHTML = "";
    const title = document.createElement("h3");
    title.textContent = t("dashboard_recent_events");
    el.appendChild(title);
    const unavailable = document.createElement("p");
    unavailable.setAttribute("role", "status");
    unavailable.textContent = t("status_unavailable");
    el.appendChild(unavailable);
    const retry = document.createElement("button");
    retry.type = "button";
    retry.textContent = t("dashboard_events_refresh");
    retry.addEventListener("click", () => { if (dashboardEventsCanRetry()) loadDashboardEvents(); });
    el.appendChild(retry);
    dashboardEventPages.set(el, { title, unavailable, retry });
  };
  timeout = setTimeout(() => {
    if (!current()) return;
    showFailure();
    pending = false;
    controller.abort();
    setRetryDisabled(false);
  }, DASHBOARD_EVENTS_MAX_AGE_MS);
  try {
    const data = await getJson("/history/events?limit=5", { signal: controller.signal });
    if (!current()) return;
    const now = performance.now();
    if (!Number.isFinite(started) || !Number.isFinite(now) || now < started ||
        now - started >= DASHBOARD_EVENTS_MAX_AGE_MS) throw new Error("expired event page");
    logsValidateEventPage(data, null, new Set());
    if (data.entries.length > 5) throw new Error("invalid events");
    el.innerHTML = "";
    const page = { validated: true, rows: [] };
    dashboardEventPages.set(el, page);
    expiry = setTimeout(() => { if (current()) markLastKnown(); },
      DASHBOARD_EVENTS_MAX_AGE_MS - (now - started));
    const title = document.createElement("h3");
    page.title = title;
    title.textContent = t("dashboard_recent_events");
    el.appendChild(title);
    if (data.entries.length === 0) {
      const empty = document.createElement("p");
      page.empty = empty;
      empty.textContent = t("dashboard_events_empty");
      el.appendChild(empty);
      return;
    }
    const list = document.createElement("ul");
    for (const event of data.entries) {
      const item = document.createElement("li");
      page.rows.push({ item, event });
      const device = typeof event.serial === "string" ? " " + event.source + " " + event.serial : " " + event.source;
      item.textContent = event.event_type + device + ": " + event.code + " \u00b7 " + t("log_events_severity") + ": " + event.severity +
        " \u00b7 " + t("log_events_time") + ": " + event.time_us;
      list.appendChild(item);
    }
    el.appendChild(list);
    const basis = document.createElement("p");
    page.basis = basis;
    basis.textContent = t("log_events_time_basis_note");
    el.appendChild(basis);
    const note = document.createElement("p");
    page.note = note;
    note.textContent = t("dashboard_events_retained");
    el.appendChild(note);
  } catch (e) {
    if (!current()) return;
    showFailure();
  } finally {
    clearTimeout(timeout);
    if (current()) {
      pending = false;
      setRetryDisabled(false);
    }
  }
}

async function loadDashboardLogs(cursor) {
  const generation = ++dashboardLogsLoad;
  if (cursor == null) {
    dashboardLogs = [];
    dashboardCursor = null;
  }
  try {
    const q = "/history/logs?channel=any&limit=20"
      + (cursor != null ? "&cursor=" + cursor : "");
    const data = await getJson(q);
    if (generation !== dashboardLogsLoad) return;
    if (!data || !Array.isArray(data.entries)) {
      throw new Error("Invalid dashboard log response");
    }
    dashboardLogs = dashboardLogs.concat(data.entries);
    dashboardCursor = data.next_cursor;
    renderLogList(document.getElementById("log-list"), dashboardLogs, {
      nextCursor: data.next_cursor,
      onMore: () => loadDashboardLogs(dashboardCursor),
    });
  } catch (e) {
    if (generation !== dashboardLogsLoad) return;
    const el = document.getElementById("log-list");
    if (dashboardLogs.length) {
      renderLogList(el, dashboardLogs, {
        nextCursor: dashboardCursor,
        onMore: () => loadDashboardLogs(dashboardCursor),
      });
    } else {
      el.innerHTML = "";
      const title = document.createElement("h3");
      title.textContent = t("log_title");
      el.appendChild(title);
    }
    const unavailable = document.createElement("p");
    unavailable.setAttribute("role", "status");
    unavailable.textContent = t("status_unavailable");
    el.appendChild(unavailable);
  }
}
