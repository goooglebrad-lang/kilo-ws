/* Configuration section: watering mode, schedule, lanes, zones (read-only). */

async function loadConfiguration() {
  const el = document.getElementById("configuration-content");
  try {
    const [watering, schedule, lanes, zones, network, vcConfig] = await Promise.all([
      getJson("/config/watering"),
      getJson("/config/schedule"),
      getJson("/config/lanes"),
      getJson("/config/zones"),
      getJson("/network"),
      getJson("/config/vc"),
    ]);
    setState({ config: { watering, schedule, lanes, zones, network, vcConfig } });
    renderConfiguration(el, { watering, schedule, lanes, zones, network, vcConfig });
  } catch (e) {
    el.innerHTML = "";
    el.appendChild(errorText(e));
  }
}

function renderConfiguration(el, cfg) {
  el.innerHTML = "";

  const wateringCard = document.createElement("div");
  renderWateringMode(wateringCard, cfg.watering, saveWatering);
  el.appendChild(wateringCard);

  const scheduleCard = document.createElement("div");
  renderSchedule(scheduleCard, cfg.schedule, saveSchedule);
  el.appendChild(scheduleCard);

  const lanesCard = document.createElement("div");
  renderLaneControl(lanesCard, cfg.lanes.lanes || [], saveLane);
  el.appendChild(lanesCard);

  const networkCard = document.createElement("div");
  renderNetwork(networkCard, cfg.network);
  el.appendChild(networkCard);

  const vcConfigCard = document.createElement("div");
  renderVcConfig(vcConfigCard, cfg.zones.zones || [], cfg.vcConfig, saveVcConfig);
  el.appendChild(vcConfigCard);

  const zonesCard = document.createElement("div");
  zonesCard.className = "config-card";
  const zonesTitle = document.createElement("h3");
  zonesTitle.textContent = t("config_zones");
  zonesCard.appendChild(zonesTitle);
  const zonesState = document.createElement("p");
  zonesState.textContent = t("config_status") + ": "
    + (cfg.zones.configured ? t("config_configured") : t("config_unconfigured"));
  zonesCard.appendChild(zonesState);
  const zonesList = document.createElement("ul");
  for (const z of cfg.zones.zones || []) {
    const zoneItem = document.createElement("li");
    const heading = document.createElement("strong");
    heading.textContent = t("config_network") + " " + z.id;
    zoneItem.appendChild(heading);
    const vcList = document.createElement("ul");
    for (const vc of z.vcs || []) {
      const vcItem = document.createElement("li");
      vcItem.textContent = t("config_vc") + " " + vc.serial;
      vcList.appendChild(vcItem);
    }
    zoneItem.appendChild(vcList);
    zonesList.appendChild(zoneItem);
  }
  zonesCard.appendChild(zonesList);
  el.appendChild(zonesCard);
}

function renderNetwork(el, network) {
  el.className = "config-card";
  const title = document.createElement("h3");
  title.textContent = t("config_network_status");
  el.appendChild(title);

  if (!network) {
    const p = document.createElement("p");
    p.textContent = t("status_unavailable");
    el.appendChild(p);
    return;
  }

  const bus = document.createElement("p");
  bus.className = "network-bus network-bus-" + (network.bus || "unknown");
  bus.textContent = t("network_bus") + ": " + t("network_bus_" + (network.bus || "unknown"));
  el.appendChild(bus);

  const found = document.createElement("p");
  found.textContent = (network.pc_count || 0) + " " + t("network_pc_short")
    + " / " + (network.vc_count || 0) + " " + t("network_vc_short");
  el.appendChild(found);

  const list = document.createElement("ul");
  for (const pc of network.pcs || []) {
    const li = document.createElement("li");
    li.className = pc.online ? "status-online" : "status-offline";
    li.textContent = "PC " + pc.serial + " — "
      + (pc.online ? t("status_online") : t("status_offline"));
    list.appendChild(li);
  }
  for (const vc of network.vcs || []) {
    const li = document.createElement("li");
    li.className = vc.online ? "status-online" : "status-offline";
    li.textContent = "VC " + vc.serial + " (" + t("config_network") + " " + vc.line + ") — "
      + (vc.online ? t("status_online") : t("status_offline"));
    list.appendChild(li);
  }
  el.appendChild(list);
}

async function saveWatering(patch) {
  try {
    await postJson("/config/watering", patch);
    await loadConfiguration();
  } catch (e) {
    report(e);
  }
}

async function saveSchedule(patch) {
  try {
    await postJson("/config/schedule", patch);
    await loadConfiguration();
  } catch (e) {
    report(e);
  }
}

async function saveLane(patch) {
  try {
    await postJson("/config/lanes", patch);
    await loadConfiguration();
  } catch (e) {
    report(e);
  }
}

async function saveVcConfig(patch) {
  try {
    await postJson("/config/vc", patch);
    await loadConfiguration();
  } catch (e) {
    report(e);
  }
}
