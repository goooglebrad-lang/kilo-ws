/* Configuration section: watering mode, schedule, lanes, zones (read-only). */

async function loadConfiguration() {
  const el = document.getElementById("configuration-content");
  try {
    const [watering, schedule, lanes, zones] = await Promise.all([
      getJson("/config/watering"),
      getJson("/config/schedule"),
      getJson("/config/lanes"),
      getJson("/config/zones"),
    ]);
    setState({ config: { watering, schedule, lanes, zones } });
    renderConfiguration(el, { watering, schedule, lanes, zones });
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
    const li = document.createElement("li");
    li.textContent = typeof z === "string" ? z : JSON.stringify(z);
    zonesList.appendChild(li);
  }
  zonesCard.appendChild(zonesList);
  el.appendChild(zonesCard);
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
