/* ScheduleSettings: period radios + start time + frequency, with save. */

function renderSchedule(el, schedule, onSave) {
  el.innerHTML = "";
  const card = document.createElement("div");
  card.className = "config-card";

  const head = document.createElement("div");
  head.className = "card-head";
  const title = document.createElement("h3");
  title.textContent = t("config_schedule");
  const help = helpButton("help_legacy_schedule_name");
  attachHelp(help, () => t("help_legacy_schedule_text"));
  head.appendChild(title);
  head.appendChild(help);
  card.appendChild(head);

  const fieldset = document.createElement("fieldset");
  fieldset.className = "radio-group";
  const nightRadio = makeRadio("schedule-period", "night", t("config_night"),
    schedule.period === "night");
  const dayRadio = makeRadio("schedule-period", "day", t("config_day"),
    schedule.period === "day");
  const alldayRadio = makeRadio("schedule-period", "allday", t("config_allday"),
    schedule.period === "allday");
  fieldset.appendChild(nightRadio);
  fieldset.appendChild(dayRadio);
  fieldset.appendChild(alldayRadio);
  card.appendChild(fieldset);

  const timeRow = document.createElement("label");
  timeRow.className = "field";
  const timeLab = document.createElement("span");
  timeLab.textContent = t("config_start_time");
  const timeInput = document.createElement("input");
  timeInput.type = "time";
  timeInput.value = schedule.start_time || "00:00";
  timeRow.appendChild(timeLab);
  timeRow.appendChild(timeInput);
  card.appendChild(timeRow);

  const freqRow = document.createElement("div");
  freqRow.className = "field freq";
  freqRow.appendChild(document.createTextNode(t("config_times_per")));
  const timesInput = document.createElement("input");
  timesInput.type = "number";
  timesInput.min = "1";
  timesInput.value = String(schedule.frequency_times);
  const daysInput = document.createElement("input");
  daysInput.type = "number";
  daysInput.min = "1";
  daysInput.value = String(schedule.frequency_per_days);
  freqRow.appendChild(timesInput);
  freqRow.appendChild(document.createTextNode(" " + t("config_days")));
  freqRow.appendChild(daysInput);
  card.appendChild(freqRow);

  const save = document.createElement("button");
  save.type = "button";
  save.className = "primary";
  save.textContent = t("config_save");
  save.addEventListener("click", () => {
    let period = "night";
    if (dayRadio.checked) period = "day";
    else if (alldayRadio.checked) period = "allday";
    onSave({
      period: period,
      start_time: timeInput.value || "00:00",
      frequency_times: parseInt(timesInput.value, 10),
      frequency_per_days: parseInt(daysInput.value, 10),
    });
  });
  card.appendChild(save);

  el.appendChild(card);
}
