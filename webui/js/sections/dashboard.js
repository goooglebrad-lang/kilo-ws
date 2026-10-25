/* Dashboard section: Status Card + Debug Panel + Log List. */

let dashboardLogs = [];
let dashboardCursor = null;

async function loadDashboard() {
  await Promise.all([loadDashboardStatus(), loadDashboardTelemetry(),
                     loadDashboardLogs(null)]);
}

async function loadDashboardStatus() {
  try {
    const status = await getJson("/status");
    const merged = Object.assign({}, state.status, status);
    setState({ status: merged });
    renderDebugPanel(document.getElementById("debug-panel"), merged);
  } catch (e) {
    renderDebugPanel(document.getElementById("debug-panel"), state.status);
  }
}

async function loadDashboardTelemetry() {
  try {
    const telemetry = await getJson("/telemetry/current");
    setState({ telemetry: telemetry });
    renderStatusCard(document.getElementById("status-card"), telemetry);
  } catch (e) {
    renderStatusCard(document.getElementById("status-card"), null);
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
