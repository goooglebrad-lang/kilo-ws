/* Router + boot: show the active section, wire SSE, keep the footer fresh. */

const routes = {
  dashboard: loadDashboard,
  control: loadControl,
  watering: loadWatering,
  diagnostics: loadDiagnostics,
  configuration: loadConfiguration,
  maintenance: loadMaintenance,
  history: loadHistory,
  "system-checks": loadSystemChecks,
  updates: loadUpdates,
};

function currentRoute() {
  const h = window.location.hash.replace(/^#/, "");
  return routes[h] ? h : "dashboard";
}

function activate() {
  const name = currentRoute();
  if (name !== "control") leaveControl();
  if (name !== "history") leaveHistory();
  if (name !== "diagnostics") leaveDiagnostics();
  if (name !== "watering") leaveWatering();
  for (const id of Object.keys(routes)) {
    document.getElementById(id).hidden = (id !== name);
  }
  document.querySelectorAll(".app-nav a").forEach((a) => {
    const on = a.getAttribute("data-route") === name;
    a.setAttribute("aria-current", on ? "page" : "false");
    a.classList.toggle("active", on);
  });
  routes[name]();
  updateFooterTs();
}

function updateFooterTs() {
  const d = new Date();
  const yy = String(d.getFullYear()).slice(-2);
  document.getElementById("footer-ts").textContent =
    pad2num(d.getDate()) + "/" + pad2num(d.getMonth() + 1) + "/" + yy + " "
    + pad2num(d.getHours()) + ":" + pad2num(d.getMinutes());
  updateHeaderClock(d, yy);
}

/* Header date/time boxes (DD/MM/YY + HH:MM), matching the footer. */
function updateHeaderClock(d, yy) {
  const dateEl = document.getElementById("header-date");
  const timeEl = document.getElementById("header-time");
  if (dateEl) {
    dateEl.textContent = pad2num(d.getDate()) + "/" + pad2num(d.getMonth() + 1)
      + "/" + yy;
  }
  if (timeEl) {
    timeEl.textContent = pad2num(d.getHours()) + ":" + pad2num(d.getMinutes());
  }
}

function pad2num(n) {
  return (n < 10 ? "0" : "") + n;
}

let dashboardSnapshot = null;
subscribe(() => {
  renderHeader();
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
  if (!document.hidden) {
    setState({ connected: false, connection: "connecting" });
    connectSSE();
  }
});
window.addEventListener("pageshow", event => {
  if (event.persisted) {
    setState({ connected: false, connection: "connecting" });
    connectSSE();
  }
});

window.addEventListener("hashchange", activate);

function boot() {
  renderSafetyControls(document.getElementById("safety-controls"));
  renderHeader();
  activate();
  connectSSE();
  setInterval(updateFooterTs, 30000);
}

boot();
