/* Dashboard section: Status Card + Debug Panel + Log List. */

let dashboardLogs = [];
let dashboardCursor = null;
let dashboardStatusLoad = 0;
let dashboardTelemetryLoad = 0;
let dashboardEnvironmentLoad = 0;

async function loadDashboard() {
  await Promise.all([loadDashboardStatus(), loadDashboardTelemetry(),
                     loadDashboardEnvironment(), loadDashboardWifi(),
                     loadDashboardLogs(null)]);
}

async function loadDashboardStatus() {
  const generation = ++dashboardStatusLoad;
  try {
    const status = await getJson("/status");
    if (generation !== dashboardStatusLoad) return;
    const merged = Object.assign({}, state.status, status);
    setState({ status: merged });
    renderDebugPanel(document.getElementById("debug-panel"), snapshotFresh() ? state.snapshot : null);
    renderStatusCard(document.getElementById("status-card"), state.telemetry,
      state.environment, merged);
  } catch (e) {
    if (generation !== dashboardStatusLoad) return;
    renderDebugPanel(document.getElementById("debug-panel"), snapshotFresh() ? state.snapshot : null);
  }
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
    if (info && info.url) {
      const label = document.createElement("p");
      label.textContent = t("config_wifi_url") + ": " + info.url;
      const qr = document.createElement("pre");
      qr.className = "qr-placeholder";
      qr.textContent = "[QR] " + info.url;
      el.appendChild(label);
      el.appendChild(qr);
    } else {
      const label = document.createElement("p");
      label.textContent = t("config_wifi_no_url");
      el.appendChild(label);
    }
  } catch (e) {
    el.innerHTML = "";
  }
}

async function loadDashboardLogs(cursor) {
  try {
    const q = "/history/logs?channel=any&limit=20"
      + (cursor != null ? "&cursor=" + cursor : "");
    const data = await getJson(q);
    if (cursor == null) {
      dashboardLogs = [];
    }
    dashboardLogs = dashboardLogs.concat(data.entries || []);
    dashboardCursor = data.next_cursor;
    renderLogList(document.getElementById("log-list"), dashboardLogs, {
      nextCursor: data.next_cursor,
      onMore: () => loadDashboardLogs(dashboardCursor),
    });
  } catch (e) {
    renderLogList(document.getElementById("log-list"), [], {});
  }
}
