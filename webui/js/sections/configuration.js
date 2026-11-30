/* Configuration section: network, per-VC config, zones, controller settings. */

async function loadConfiguration() {
  const el = document.getElementById("configuration-content");
  try {
    const [zones, network, vcConfig, settings, provisioning] = await Promise.all([
      getJson("/config/zones"),
      getJson("/network"),
      getJson("/config/vc"),
      getJson("/config/settings"),
      getJson("/config/network"),
    ]);
    setState({ config: Object.assign({}, state.config, { zones, network, vcConfig, settings, provisioning }) });
    renderConfiguration(el, { zones, network, vcConfig, settings, provisioning });
  } catch (e) {
    el.innerHTML = "";
    el.appendChild(errorText(e));
  }
}

function renderConfiguration(el, cfg) {
  el.innerHTML = "";

  const provisioningCard = document.createElement("div");
  renderProvisioning(provisioningCard, cfg.provisioning);
  el.appendChild(provisioningCard);

  const networkCard = document.createElement("div");
  renderNetwork(networkCard, cfg.network);
  el.appendChild(networkCard);

  const vcConfigCard = document.createElement("div");
  renderVcConfig(vcConfigCard, cfg.zones.zones || [], cfg.vcConfig, saveVcConfig);
  el.appendChild(vcConfigCard);

  const settingsCard = document.createElement("div");
  renderSettings(settingsCard, cfg.settings, saveSettings);
  el.appendChild(settingsCard);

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


function renderProvisioning(el, info) {
  el.innerHTML = "";
  el.className = "config-card";
  const title = document.createElement("h3");
  title.textContent = t("config_wifi");
  el.appendChild(title);

  const status = document.createElement("p");
  status.textContent = t("config_wifi_status") + ": "
    + (info ? t("wifi_status_" + (info.status || "disconnected")) : t("status_unavailable"));
  el.appendChild(status);

  const ssidLabel = document.createElement("label");
  ssidLabel.textContent = t("config_wifi_ssid");
  const ssid = document.createElement("input");
  ssid.value = info ? info.ssid || "" : "";
  ssid.maxLength = 32;
  ssidLabel.appendChild(ssid);
  el.appendChild(ssidLabel);

  const passLabel = document.createElement("label");
  passLabel.textContent = t("config_wifi_passphrase");
  const pass = document.createElement("input");
  pass.type = "password";
  pass.maxLength = 64;
  pass.placeholder = info && info.passphrase_set ? t("config_wifi_keep_pass") : "";
  passLabel.appendChild(pass);
  el.appendChild(passLabel);

  const clearLabel = document.createElement("label");
  const clear = document.createElement("input");
  clear.type = "checkbox";
  clearLabel.appendChild(clear);
  clearLabel.appendChild(document.createTextNode(t("config_wifi_clear_pass")));
  el.appendChild(clearLabel);
  const warning = document.createElement("p");
  warning.setAttribute("role", "alert");
  el.appendChild(warning);

  const save = document.createElement("button");
  save.type = "button";
  save.textContent = t("config_wifi_save");
  // The durable network counter is uint32, so a JSON number is exact here.
  let editable = !!info && Number.isInteger(info.revision)
    && info.revision >= 0 && info.revision < 0xfffffffe;
  let busy = false;
  save.disabled = !editable;
  const reload = document.createElement("button");
  reload.type = "button";
  reload.textContent = "Reload WiFi settings (discard edits)";
  reload.addEventListener("click", async () => {
    if (busy) return;
    busy = true;
    editable = false;
    save.disabled = true;
    reload.disabled = true;
    ssid.disabled = pass.disabled = clear.disabled = true;
    try {
      renderProvisioning(el, await getJson("/config/network"));
    } catch (e) {
      warning.textContent = "Unable to reload WiFi settings. No changes were sent.";
      busy = false;
      reload.disabled = false;
      report(e);
    }
  });
  save.addEventListener("click", async () => {
    if (busy || !editable) return;
    if (clear.checked && pass.value) {
      warning.textContent = t("config_wifi_clear_conflict");
      return;
    }
    warning.textContent = "";
    busy = true;
    save.disabled = true;
    reload.disabled = true;
    ssid.disabled = pass.disabled = clear.disabled = true;
    try {
      const patch = { ssid: ssid.value, expected_revision: info.revision };
      if (clear.checked || pass.value) patch.passphrase = pass.value;
      const saved = await postJson("/config/network", patch);
      renderProvisioning(el, saved);
    } catch (e) {
      // A lost response may already have committed. Never rebase or replay edits.
      editable = false;
      busy = false;
      reload.disabled = false;
      pass.value = "";
      clear.checked = false;
      warning.textContent = e.status === 409
        ? "WiFi settings changed in another editor. Reload and review before saving."
        : "Save was not confirmed. Reload and review WiFi settings before saving again.";
      report(e);
    }
  });
  el.appendChild(save);
  el.appendChild(reload);

  /* URL/QR placeholder: rendered client-side from the reported local URL. */
  const url = info && info.url ? info.url : "";
  const urlLine = document.createElement("p");
  urlLine.className = "wifi-url";
  urlLine.textContent = url ? t("config_wifi_url") + ": " + url : t("config_wifi_no_url");
  el.appendChild(urlLine);
  if (url) {
    const qr = document.createElement("pre");
    qr.className = "qr-placeholder";
    qr.textContent = "[QR] " + url;
    el.appendChild(qr);
  }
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

async function saveVcConfig(patch) {
  try {
    await postJson("/config/vc", patch);
    await loadConfiguration();
  } catch (e) {
    report(e);
  }
}

async function saveSettings(patch) {
  try {
    await postJson("/config/settings", patch);
    await loadConfiguration();
  } catch (e) {
    report(e);
  }
}
