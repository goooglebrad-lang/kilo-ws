/* Maintenance section: tank status + fill/blow-out/load operations. */

let maintenanceLoad = 0;

async function loadMaintenance() {
  const generation = ++maintenanceLoad;
  const el = document.getElementById("maintenance-content");
  try {
    let owner;
    try { owner = await getJson("/config/owner"); }
    catch (e) { if (e.status !== 404) throw e; }
    if (owner && typeof owner.available !== "boolean" && typeof owner.durable !== "boolean") {
      throw new Error(t("maintenance_owner_missing"));
    }
    const maintenance = await getJson("/maintenance");
    if (generation !== maintenanceLoad) return;
    if ((owner && (owner.available || owner.durable)) || maintenance.source === "owner") {
      renderOwnerMaintenance(el, maintenance);
      return;
    }
    setState({ maintenance: maintenance });
    renderMaintenanceSection(el, maintenance);
  } catch (e) {
    if (generation !== maintenanceLoad) return;
    el.innerHTML = "";
    el.appendChild(errorText(e));
  }
}

function renderOwnerMaintenance(el, maintenance) {
  el.innerHTML = "";
  const card = document.createElement("div");
  card.className = "config-card";
  el.appendChild(card);
  const title = document.createElement("h3");
  title.textContent = t("maintenance_owner_title");
  card.appendChild(title);
  const notice = document.createElement("p");
  notice.textContent = t("maintenance_owner_notice");
  card.appendChild(notice);
  if (maintenance.source !== "owner" || maintenance.read_only !== true || maintenance.readable !== true || !maintenance.budget) {
    const unavailable = document.createElement("p");
    unavailable.className = "error";
    unavailable.textContent = t("maintenance_owner_missing");
    card.appendChild(unavailable);
    return;
  }
  const budget = maintenance.budget;
  const dl = document.createElement("dl");
  dl.className = "debug-dl";
  const exact = value => typeof value === "string" && /^(0|[1-9][0-9]{0,19})$/.test(value) &&
    BigInt(value) <= 18446744073709551615n ? value : t("status_unavailable");
  for (const key of ["profile_known", "ready", "tank_known", "uncertain", "lifetime_charge_saturated"]) {
    appendMaintenance(dl, t("maintenance_owner_" + key), typeof budget[key] === "boolean" ? String(budget[key]) : t("status_unavailable"));
  }
  for (const key of ["profile_id", "capacity_ul", "protected_reserve_ul", "inventory_ul", "conservative_inventory_ul",
    "spendable_ul", "lifetime_conservative_charge_ul", "high_water_id"]) {
    appendMaintenance(dl, t("maintenance_owner_" + key), exact(key === "inventory_ul" && budget.tank_known !== true ? null : budget[key]));
  }
  card.appendChild(dl);
}

function renderMaintenanceSection(el, maintenance) {
  el.innerHTML = "";

  const card = document.createElement("div");
  card.className = "config-card";

  const title = document.createElement("h3");
  title.textContent = t("maintenance_title");
  card.appendChild(title);

  if (!maintenance) {
    const p = document.createElement("p");
    p.textContent = t("status_unavailable");
    card.appendChild(p);
    el.appendChild(card);
    return;
  }

  const dl = document.createElement("dl");
  dl.className = "debug-dl";
  const ml = (ul) => (typeof ul === "number" ? Math.round(ul / 1000) + " ml" : t("status_unavailable"));
  appendMaintenance(dl, t("maintenance_op"), t("maintenance_op_" + (maintenance.op || "none")));
  appendMaintenance(dl, t("maintenance_capacity"), ml(maintenance.capacity_ul));
  appendMaintenance(dl, t("maintenance_available"), ml(maintenance.available_ul));
  appendMaintenance(dl, t("maintenance_commissioned"), ml(maintenance.commissioned_ul));
  appendMaintenance(dl, t("maintenance_op_applied"), ml(maintenance.op_applied_ul));
  appendMaintenance(dl, t("maintenance_op_limit"), ml(maintenance.op_limit_ul));
  appendMaintenance(dl, t("maintenance_ready_power_off"),
    maintenance.ready_for_power_off ? t("status_ok") : t("status_offline"));
  appendMaintenance(dl, t("maintenance_empty_tank_fault"),
    maintenance.empty_tank_fault ? t("status_error") : t("status_ok"));
  card.appendChild(dl);

  const volume = document.createElement("label");
  volume.className = "field";
  const span = document.createElement("span");
  span.textContent = t("maintenance_volume");
  const input = document.createElement("input");
  input.type = "number";
  input.value = "1000";
  volume.appendChild(span);
  volume.appendChild(input);
  card.appendChild(volume);

  const actions = document.createElement("div");
  actions.className = "debug-actions";
  for (const op of ["fill", "blowout", "load"]) {
    const btn = document.createElement("button");
    btn.type = "button";
    btn.textContent = t("maintenance_" + op);
    btn.addEventListener("click", () => {
      postJson("/maintenance/" + op, { volume_ml: parseInt(input.value, 10) })
        .then(loadMaintenance).catch((e) => {
          alert(String(e.message).indexOf("409") >= 0 ? "BUSY" : e.message);
        });
    });
    actions.appendChild(btn);
  }
  card.appendChild(actions);

  el.appendChild(card);
}

function appendMaintenance(dl, key, value) {
  const dt = document.createElement("dt");
  dt.textContent = key;
  const dd = document.createElement("dd");
  dd.textContent = value == null ? "\u2014" : String(value);
  dl.appendChild(dt);
  dl.appendChild(dd);
}
