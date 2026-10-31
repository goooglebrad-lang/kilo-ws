/* Dashboard section: Status Card + Debug Panel + Log List. */

let dashboardLogs = [];
let dashboardCursor = null;

async function loadDashboard() {
  await Promise.all([loadDashboardStatus(), loadDashboardTelemetry(),
                     loadDashboardEnvironment(), loadDashboardWifi(),
                     loadDashboardLogs(null)]);
}

async function loadDashboardStatus() {
  try {
    const status = await getJson("/status");
    const merged = Object.assign({}, state.status, status);
    setState({ status: merged });
    renderDebugPanel(document.getElementById("debug-panel"), merged);
    renderStatusCard(document.getElementById("status-card"), state.telemetry,
      state.environment, merged);
  } catch (e) {
    renderDebugPanel(document.getElementById("debug-panel"), state.status);
  }
}

async function loadDashboardTelemetry() {
  try {
    const telemetry = await getJson("/telemetry/current");
    setState({ telemetry: telemetry });
    renderStatusCard(document.getElementById("status-card"), telemetry,
      state.environment, state.status);
  } catch (e) {
    renderStatusCard(document.getElementById("status-card"), null,
      state.environment, state.status);
  }
}

/* Environmental gauges (light/temp/pressure) from the first online VC. */
async function loadDashboardEnvironment() {
  try {
    const devices = await getJson("/telemetry/devices");
    const vcs = (devices && devices.devices) || [];
    const online = vcs.filter((v) => v.online);
    setState({ environment: online.length ? online[0] : null });
    renderStatusCard(document.getElementById("status-card"), state.telemetry,
      state.environment, state.status);
  } catch (e) {
    setState({ environment: null });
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
