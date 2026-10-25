/* DashboardHeader: brand + connection + device status (text independent of color). */

function renderHeader() {
  const line = document.getElementById("status-line");
  const dev = document.getElementById("device-status");

  if (!state.connected) {
    line.textContent = t("status_unreachable");
    line.className = "dot dot-err";
    dev.textContent = t("status_unknown");
    dev.className = "dot dot-unknown";
    return;
  }

  line.textContent = t("status_connected");
  line.className = "dot dot-ok";

  const degraded = state.status && state.status.degraded === true;
  dev.textContent = degraded ? t("status_warn") : t("status_ok");
  dev.className = degraded ? "dot dot-warn" : "dot dot-ok";
}
