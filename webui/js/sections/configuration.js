/* Configuration section: network, per-VC config, zones, controller settings. */

async function loadConfiguration() {
  const el = document.getElementById("configuration-content");
  el.innerHTML = "";
  const provisioningCard = document.createElement("div");
  const networkCard = document.createElement("div");
  const policyCard = document.createElement("div");
  el.appendChild(provisioningCard);
  el.appendChild(networkCard);
  el.appendChild(policyCard);
  // Independent cards stay usable even when another service is unavailable.
  await Promise.all([
    loadConfigurationCard(provisioningCard, "/config/network", "provisioning", renderProvisioning),
    loadConfigurationCard(networkCard, "/network", "network", renderNetwork),
    loadConfigurationPolicy(policyCard),
  ]);
}

async function loadConfigurationCard(el, path, key, render) {
  try {
    const value = await getJson(path);
    setState({ config: Object.assign({}, state.config, { [key]: value }) });
    render(el, value);
  } catch (e) {
    render(el, null);
    el.appendChild(errorText(e));
  }
}

async function loadConfigurationPolicy(el) {
  try {
    const owner = await getJson("/config/owner");
    if (!owner || typeof owner.attached !== "boolean") throw new Error("Owner capability unavailable");
    if (owner.attached) {
      await renderOwnerConfiguration(el, owner);
      return;
    }
    const [zones, vcConfig, settings] = await Promise.all([
      getJson("/config/zones"),
      getJson("/config/vc"),
      getJson("/config/settings"),
    ]);
    setState({ config: Object.assign({}, state.config, { zones, vcConfig, settings }) });
    renderConfiguration(el, { zones, vcConfig, settings });
  } catch (e) {
    el.innerHTML = "";
    el.appendChild(errorText(e));
  }
}

async function renderOwnerConfiguration(el, owner) {
  el.className = "config-card";
  const title = document.createElement("h3");
  title.textContent = t("config_zones");
  el.appendChild(title);
  const notice = document.createElement("p");
  notice.textContent = "Owner configuration is read-only here. Edit commissioned zone policies on the Watering page; legacy VC and controller settings are unsupported.";
  el.appendChild(notice);
  if (owner.available !== true) {
    const unavailable = document.createElement("p");
    unavailable.textContent = t("status_unavailable");
    el.appendChild(unavailable);
    return;
  }
  const decimal = value => typeof value === "string" && /^(0|[1-9][0-9]{0,19})$/.test(value)
    && BigInt(value) <= 18446744073709551615n;
  if (!decimal(owner.revision)) throw new Error("Invalid owner revision");
  const zones = [], ids = new Set();
  let offset = 0, total;
  do {
    const page = await getJson("/config/owner/zones?offset=" + offset + "&expected_revision=" + owner.revision);
    if (!page || page.available !== true || page.revision !== owner.revision || page.offset !== offset
        || !Number.isInteger(page.total) || page.total < 0 || page.total > 36
        || (total !== undefined && page.total !== total) || !Array.isArray(page.zones)
        || page.zones.length > 4 || offset + page.zones.length > page.total) {
      throw new Error("Invalid owner configuration page");
    }
    total = page.total;
    for (const zone of page.zones) {
      if (!zone || !decimal(zone.id) || zone.id === "0" || ids.has(zone.id)
          || !Number.isInteger(zone.pc_serial) || zone.pc_serial < 1 || zone.pc_serial > 0xffffffff
          || !Number.isInteger(zone.vc_serial) || zone.vc_serial < 0 || zone.vc_serial > 0xffffffff
          || !Number.isInteger(zone.outlet) || zone.outlet < 0 || zone.outlet > 3
          || ![0, 1, 2].includes(zone.policy)) throw new Error("Invalid owner zone");
      ids.add(zone.id);
      zones.push(zone);
    }
    const end = offset + page.zones.length;
    if (page.next_offset !== (end === total ? null : end) || (end < total && end <= offset)) {
      throw new Error("Invalid owner configuration continuation");
    }
    offset = page.next_offset;
  } while (offset !== null);
  const revision = document.createElement("p");
  revision.textContent = "Revision: " + owner.revision;
  el.appendChild(revision);
  const list = document.createElement("ul");
  for (const zone of zones) {
    const item = document.createElement("li");
    item.textContent = "Zone " + zone.id + ": PC " + zone.pc_serial + " / VC " + zone.vc_serial
      + " / Outlet " + zone.outlet + " / " + ["OFF", "Schedule", "Moisture"][zone.policy];
    list.appendChild(item);
  }
  el.appendChild(list);
  if (!zones.length) {
    const empty = document.createElement("p");
    empty.textContent = t("config_unconfigured");
    el.appendChild(empty);
  }
  setState({ config: Object.assign({}, state.config, { owner, ownerZones: zones }) });
}

function renderConfiguration(el, cfg) {
  el.innerHTML = "";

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
