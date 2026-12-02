/* DashboardHeader: brand + connection + device status (text independent of color). */

function renderHeader() {
  const line = document.getElementById("status-line");
  const dev = document.getElementById("device-status");

  if (!snapshotFresh()) {
    line.textContent = t(state.connection === "connecting" ? "status_connecting" : "status_unreachable");
    line.className = "dot dot-err";
    dev.textContent = t("status_unknown");
    dev.className = "dot dot-unknown";
    return;
  }

  line.textContent = t(state.connection === "refreshing" ? "status_refreshing" : "status_connected");
  line.className = "dot dot-ok";

  const health = liveHealth();
  dev.textContent = t("status_" + health);
  dev.className = "dot dot-" + health;
}
