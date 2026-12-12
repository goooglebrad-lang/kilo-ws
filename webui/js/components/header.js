/* DashboardHeader: brand + connection + device status (text independent of color). */

let connectionAnnouncement = "status_connecting";

function renderHeader() {
  const line = document.getElementById("status-line");
  const dev = document.getElementById("device-status");
  const connectionIcon = document.getElementById("connection-icon");
  const deviceIcon = document.getElementById("device-icon");
  const announcement = document.getElementById("connection-announcement");
  const setText = (element, text) => { if (element.textContent !== text) element.textContent = text; };
  line.lang = dev.lang = announcement.lang = currentLocale;

  if (!snapshotFresh()) {
    const text = t(state.connection === "connecting" ? "status_connecting" : "status_unreachable");
    setText(line, text);
    if (state.connection !== "connecting") connectionAnnouncement = "status_unreachable";
    else if (connectionAnnouncement === "status_connected") connectionAnnouncement = "status_connecting";
    setText(announcement, t(connectionAnnouncement));
    line.className = "dot dot-err";
    connectionIcon.textContent = state.connection === "connecting" ? "?" : "✖";
    setText(dev, t("status_unknown"));
    dev.className = "dot dot-unknown";
    deviceIcon.textContent = "?";
    return;
  }

  setText(line, t(state.connection === "refreshing" ? "status_refreshing" : "status_connected"));
  connectionAnnouncement = "status_connected";
  setText(announcement, t(connectionAnnouncement));
  line.className = "dot dot-ok";
  connectionIcon.textContent = state.connection === "refreshing" ? "⚠" : "✔";

  const health = liveHealth();
  setText(dev, t("status_" + health));
  dev.className = "dot dot-" + health;
  deviceIcon.textContent = health === "ok" ? "✔" : health === "warn" ? "⚠" : "?";
}
