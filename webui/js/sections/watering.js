/* Watering section: mode/schedule/lane (global) + per-zone irrigation + manual. */

async function loadWatering() {
  const el = document.getElementById("watering-content");
  try {
    const [watering, schedule, lanes, zones] = await Promise.all([
      getJson("/config/watering"),
      getJson("/config/schedule"),
      getJson("/config/lanes"),
      getJson("/config/zones"),
    ]);
    setState({ config: Object.assign({}, state.config, { watering, schedule, lanes, zones }) });
    renderWatering(el, { watering, schedule, lanes, zones });
  } catch (e) {
    el.innerHTML = "";
    el.appendChild(errorText(e));
  }
}

function renderWatering(el, cfg) {
  el.innerHTML = "";

  const manualCard = document.createElement("div");
  renderManualWatering(manualCard);
  el.appendChild(manualCard);

  const modeCard = document.createElement("div");
  renderWateringMode(modeCard, cfg.watering, saveWatering);
  el.appendChild(modeCard);

  const scheduleCard = document.createElement("div");
  renderSchedule(scheduleCard, cfg.schedule, saveSchedule);
  el.appendChild(scheduleCard);

  const zonesCard = document.createElement("div");
  renderZoneConfig(zonesCard, cfg.zones, saveZone, editZone);
  el.appendChild(zonesCard);

  const lanesCard = document.createElement("div");
  renderLaneControl(lanesCard, cfg.lanes.lanes || [], saveLane);
  el.appendChild(lanesCard);
}

function renderManualWatering(el) {
  el.innerHTML = "";
  const card = document.createElement("div");
  card.className = "config-card";

  const head = document.createElement("div");
  head.className = "card-head";
  const title = document.createElement("h3");
  title.textContent = t("watering_run_state");
  head.appendChild(title);
  card.appendChild(head);

  const target = document.createElement("label");
  target.className = "field";
  const span = document.createElement("span");
  span.textContent = t("watering_target");
  const input = document.createElement("input");
  input.type = "text";
  input.placeholder = "VC-0001";
  target.appendChild(span);
  target.appendChild(input);
  card.appendChild(target);

  const actions = document.createElement("div");
  actions.className = "debug-actions";
  for (const op of ["start", "stop", "abort"]) {
    const btn = document.createElement("button");
    btn.type = "button";
    btn.textContent = t("watering_" + op);
    btn.addEventListener("click", () => {
      const body = {};
      if (op === "start" && input.value) {
        body.vc_serial = input.value;
      } else if (input.value) {
        body.vc_serial = input.value;
      }
      postJson("/watering/" + op, body).then(() => {
        report({ message: t("watering_" + op) + " ok" });
      }).catch(report);
    });
    actions.appendChild(btn);
  }
  card.appendChild(actions);

  el.appendChild(card);
}

async function saveWatering(patch) {
  try {
    await postJson("/config/watering", patch);
    await loadWatering();
  } catch (e) {
    report(e);
  }
}

async function saveSchedule(patch) {
  try {
    await postJson("/config/schedule", patch);
    await loadWatering();
  } catch (e) {
    report(e);
  }
}

async function saveLane(patch) {
  try {
    await postJson("/config/lanes", patch);
    await loadWatering();
  } catch (e) {
    report(e);
  }
}

async function saveZone(patch) {
  try {
    await postJson("/config/zones", patch);
    await loadWatering();
  } catch (e) {
    report(e);
  }
}

async function editZone(op, body) {
  const paths = {
    add: "/config/zones/add",
    remove: "/config/zones/remove",
    replace: "/config/zones/vc/replace",
    reassign: "/config/zones/vc/reassign",
  };
  try {
    await postJson(paths[op], body);
    await loadWatering();
  } catch (e) {
    report(e);
  }
}
