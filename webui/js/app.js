/* Router + boot: show the active section, wire SSE, keep the footer fresh. */

const routes = {
  dashboard: loadDashboard,
  control: loadControl,
  watering: loadWatering,
  diagnostics: loadDiagnostics,
  configuration: loadConfiguration,
  maintenance: loadMaintenance,
  history: loadHistory,
  logs: loadLogs,
  "system-checks": loadSystemChecks,
  updates: loadUpdates,
};

/* Historical routes collapse onto their approved destination for the active
 * marker; Home (dashboard) marks no destination active. */
const destinations = {
  dashboard: "dashboard", control: "control", watering: "control",
  "system-checks": "system-checks", configuration: "configuration",
  maintenance: "configuration", logs: "logs", history: "history",
  diagnostics: "diagnostics", updates: "diagnostics",
};

function currentRoute() {
  const h = window.location.hash.replace(/^#/, "");
  return Object.prototype.hasOwnProperty.call(routes, h) ? h : "dashboard";
}

let restoringSetupHistory = false;
let setupHistorySkipHash = 0;
let setupHistoryIndex = 0;
let setupHistoryRestoreIndex = null;
const setupHistoryKey = "__setupNavigationIndex";
function recoverSetupHistory() {
  const state = Object.assign({}, history.state, { [setupHistoryKey]: setupHistoryIndex });
  history.replaceState(state, "", setupChecksContext.url + "#configuration");
  restoringSetupHistory = false;
  configurationAfterHistoryRestore();
  window.alert(t("config_setup_history_unavailable"));
}
window.addEventListener("popstate", event => {
  if (restoringSetupHistory) {
    if (!event.state || event.state[setupHistoryKey] !== setupHistoryRestoreIndex || location.hash !== "#configuration") {
      recoverSetupHistory();
      return;
    }
    restoringSetupHistory = false;
    configurationAfterHistoryRestore();
    return;
  }
  const next = event.state && event.state[setupHistoryKey];
  if (typeof setupChecksContext === "undefined" || !setupChecksContext ||
      !["configuration", "returning"].includes(setupChecksContext.stage) || location.hash === "#configuration") {
    if (Number.isInteger(next)) setupHistoryIndex = next;
    return;
  }
  if (!window.confirm(t("config_setup_discard_warning"))) {
    restoringSetupHistory = true;
    setupHistorySkipHash = 2;
    setupHistoryRestoreIndex = setupHistoryIndex;
    if (Number.isInteger(next) && Math.abs(next - setupHistoryIndex) === 1) {
      history.go(setupHistoryIndex - next);
    } else {
      setupHistorySkipHash = 1;
      recoverSetupHistory();
    }
  } else {
    if (Number.isInteger(next)) setupHistoryIndex = next;
    discardConfigurationVisit();
  }
});

document.addEventListener("click", event => {
  if (typeof setupChecksContext === "undefined" || !setupChecksContext ||
      !["configuration", "returning"].includes(setupChecksContext.stage) ||
      event.defaultPrevented || event.button !== 0 || event.metaKey || event.ctrlKey || event.shiftKey || event.altKey) return;
  const link = event.target.closest("a[href]");
  if (!link || link.closest("#config-setup") || link.hasAttribute("download") ||
      (link.target && link.target !== "_self")) return;
  const destination = new URL(link.href, location.href);
  if (destination.href === location.href) return;
  if (!window.confirm(t("config_setup_discard_warning"))) event.preventDefault();
  else { setupChecksContext = null; discardConfigurationVisit(); }
});

function activate(event) {
  if (event && event.type === "hashchange" && setupHistorySkipHash > 0) { setupHistorySkipHash--; return; }
  if (restoringSetupHistory) return;
  if (typeof history !== "undefined") {
    const stored = history.state && history.state[setupHistoryKey];
    if (Number.isInteger(stored)) setupHistoryIndex = stored;
    else {
      setupHistoryIndex++;
      history.replaceState(Object.assign({}, history.state, { [setupHistoryKey]: setupHistoryIndex }), "");
    }
  }
  if (typeof closeHelpPopover === "function") closeHelpPopover();
  const name = currentRoute();
  if (name !== "dashboard") invalidateDashboardBudget();
  if (typeof setupChecksContext !== "undefined" && setupChecksContext) {
    if (setupChecksContext.url !== location.pathname + location.search) setupChecksContext = null;
    else if (name === "system-checks" && ["outbound", "configuration", "returning"].includes(setupChecksContext.stage)) {
      setupChecksContext.stage = "checks";
      diagnosticsChecksFocus = "system-checks";
    } else if (name === "configuration" && setupChecksContext.stage === "checks") setupChecksContext.stage = "returning";
    else setupChecksContext = null;
  }
  if (diagnosticsChecksContext) {
    if (diagnosticsChecksContext.url !== location.pathname + location.search) diagnosticsChecksContext = null;
    else if (name === "system-checks" && diagnosticsChecksContext.stage === "outbound") diagnosticsChecksContext.stage = "checks";
    else if (name !== "diagnostics" || diagnosticsChecksContext.stage !== "checks") diagnosticsChecksContext = null;
  }
  if (name !== "control") leaveControl();
  if (name !== "history") leaveHistory();
  if (name !== "logs") leaveLogs();
  if (name !== "diagnostics") leaveDiagnostics();
  if (name !== "system-checks") leaveSystemChecks();
  if (name !== "watering") leaveWatering();
  for (const id of Object.keys(routes)) {
    document.getElementById(id).hidden = (id !== name);
  }
  const heading = document.getElementById("h-" + name);
  heading.setAttribute("tabindex", "-1");
  document.getElementById("skip-link").setAttribute("href", "#" + name);
  const destination = destinations[name] || name;
  document.querySelectorAll(".app-nav a").forEach((a) => {
    const route = a.getAttribute("data-route");
    const on = route === destination && destination !== "dashboard";
    a.setAttribute("aria-current", on ? "page" : "false");
    a.classList.toggle("active", on);
  });
  routes[name]();
  if (diagnosticsChecksFocus === name) heading.focus();
  diagnosticsChecksFocus = null;
  updateFooterTs();
}

function updateFooterTs() {
  const d = statusClockNow();
  if (d) {
    const yy = String(d.getUTCFullYear()).slice(-2);
    document.getElementById("footer-ts").textContent =
      pad2num(d.getUTCDate()) + "/" + pad2num(d.getUTCMonth() + 1) + "/" + yy + " "
      + pad2num(d.getUTCHours()) + ":" + pad2num(d.getUTCMinutes());
    updateHeaderClock(d, yy);
  } else {
    document.getElementById("footer-ts").textContent = "--/--/-- --:--";
    const dateEl = document.getElementById("header-date");
    const timeEl = document.getElementById("header-time");
    if (dateEl) dateEl.textContent = "--/--/--";
    if (timeEl) timeEl.textContent = "--:--";
  }
}

/* Header date/time boxes (DD/MM/YY + HH:MM), derived from the controller clock
 * via UTC getters so the browser timezone does not influence the display. */
function updateHeaderClock(d, yy) {
  const dateEl = document.getElementById("header-date");
  const timeEl = document.getElementById("header-time");
  if (dateEl) {
    dateEl.textContent = pad2num(d.getUTCDate()) + "/" + pad2num(d.getUTCMonth() + 1)
      + "/" + yy;
  }
  if (timeEl) {
    timeEl.textContent = pad2num(d.getUTCHours()) + ":" + pad2num(d.getUTCMinutes());
  }
}

function pad2num(n) {
  return (n < 10 ? "0" : "") + n;
}

/* Refresh the authoritative clock from /status and re-render the header/footer.
 * Failure keeps the last known epoch; updateFooterTs shows the unavailable
 * placeholder once the independent status clock expires. */
let statusClockLoad = 0;
async function refreshStatusClock() {
  const generation = ++statusClockLoad;
  const requestSequence = ++statusRequestSequence;
  const revision = statusRevision;
  const startedAt = performance.now();
  try {
    const status = await getJson("/status");
    const age = performance.now() - startedAt;
    if (generation !== statusClockLoad || revision !== statusRevision ||
        !Number.isFinite(age) || age < 0 || age >= STATUS_MAX_AGE_MS) return;
    // Bound source age from request start, not a potentially delayed receipt.
    recordStatus(status, startedAt, requestSequence);
  } catch (e) {
    /* keep last known; staleness is handled in updateFooterTs */
  }
  updateFooterTs();
}

let dashboardSnapshot = null;
subscribe(() => {
  if (!state.connected && (state.budget != null || dashboardBudgetController)) invalidateDashboardBudget();
  invalidateSetupTank();
  renderHeader();
  updateFooterTs();
  if (snapshotFresh() && state.snapshot !== dashboardSnapshot) {
    dashboardSnapshot = state.snapshot;
    if (currentRoute() === "dashboard") {
      loadDashboardStatus();
      loadDashboardTelemetry();
      loadDashboardEnvironment();
    }
  }
  const card = document.getElementById("status-card");
  if (card) renderStatusCard(card, snapshotFresh() ? state.telemetry : null,
    snapshotFresh() ? state.environment : null, state.status);
  const debug = document.getElementById("debug-panel");
  if (debug) renderDebugPanel(debug, snapshotFresh() ? state.snapshot : null);
});

document.addEventListener("visibilitychange", () => {
  if (document.hidden) { invalidateDashboardBudget(); suspendConfigurationBudget(); }
  else {
    resumeConfigurationTime();
    setState({ connected: false, connection: "connecting" });
    connectSSE();
  }
});
window.addEventListener("pagehide", () => { invalidateDashboardBudget(); suspendConfigurationBudget(); });
window.addEventListener("pageshow", event => {
  if (event.persisted) {
    if (!document.hidden) resumeConfigurationTime();
    setState({ connected: false, connection: "connecting" });
    connectSSE();
  }
});

window.addEventListener("hashchange", activate);

function boot() {
  const skipLink = document.getElementById("skip-link");
  skipLink.textContent = t("skip_to_main");
  skipLink.lang = currentLocale;
  skipLink.addEventListener("click", event => {
    if (event.defaultPrevented || event.button !== 0 || event.metaKey || event.ctrlKey || event.shiftKey || event.altKey) return;
    event.preventDefault();
    document.getElementById("h-" + currentRoute()).focus();
  });
  renderSafetyControls(document.getElementById("safety-controls"));
  renderHeader();
  activate();
  connectSSE();
  refreshStatusClock();
  setInterval(() => { refreshStatusClock(); updateFooterTs(); }, 30000);
}

boot();
