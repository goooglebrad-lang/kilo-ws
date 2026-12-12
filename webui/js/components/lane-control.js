/* LaneControl: per-lane cards (valve, volume, time, status) with save. */

function renderLaneControl(el, lanes, onSave) {
  el.innerHTML = "";
  const card = document.createElement("div");
  card.className = "config-card";

  const head = document.createElement("div");
  head.className = "card-head";
  const title = document.createElement("h3");
  title.textContent = t("config_lanes");
  head.appendChild(title);
  card.appendChild(head);

  const grid = document.createElement("div");
  grid.className = "lane-grid";

  for (const lane of lanes) {
    const lc = document.createElement("div");
    lc.className = "lane-card";

    const name = document.createElement("div");
    name.className = "lane-name";
    name.textContent = t("config_lane") + " #" + lane.id + " (" + lane.valve + ")";
    lc.appendChild(name);
    const help = helpButton("help_legacy_line_name", " #" + lane.id + " (" + lane.valve + ")");
    attachHelp(help, () => t("help_legacy_line_text"));
    lc.appendChild(help);

    const volumeRow = labeledNumber(t("config_volume"), "lane-" + lane.id + "-vol",
      lane.volume_ml);
    lc.appendChild(volumeRow);

    const timeRow = document.createElement("label");
    timeRow.className = "field";
    const timeLab = document.createElement("span");
    timeLab.textContent = t("config_time");
    const timeInput = document.createElement("input");
    timeInput.type = "time";
    timeInput.value = lane.time || "00:00";
    timeRow.appendChild(timeLab);
    timeRow.appendChild(timeInput);
    lc.appendChild(timeRow);

    const statusLine = document.createElement("div");
    statusLine.className = "lane-status";
    statusLine.textContent = t("config_status") + ": " + t("lane_status_" + lane.status);
    lc.appendChild(statusLine);

    const save = document.createElement("button");
    save.type = "button";
    save.className = "primary";
    save.textContent = t("config_save");
    save.addEventListener("click", () => {
      onSave({
        id: lane.id,
        volume_ml: parseInt(volumeRow.input.value, 10),
        time: timeInput.value || "00:00",
      });
    });
    lc.appendChild(save);

    grid.appendChild(lc);
  }

  card.appendChild(grid);
  el.appendChild(card);
}
