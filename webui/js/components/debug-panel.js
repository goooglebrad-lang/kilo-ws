/* DebugPanel: expand/collapse + navigate to Diagnostics / Configuration. */

function renderDebugPanel(el, status) {
  el.innerHTML = "";

  const panel = document.createElement("div");
  panel.className = "debug-panel";

  const head = document.createElement("button");
  head.type = "button";
  head.className = "debug-head";
  head.setAttribute("aria-expanded", "false");
  head.textContent = t("debug_title") + " \u25B6";
  panel.appendChild(head);

  const body = document.createElement("div");
  body.className = "debug-body";
  body.hidden = true;
  panel.appendChild(body);

  head.addEventListener("click", () => {
    const open = body.hidden;
    body.hidden = !open;
    head.setAttribute("aria-expanded", String(open));
    head.textContent = t("debug_title") + (open ? " \u25BC" : " \u25B6");
  });

  const dl = document.createElement("dl");
  dl.className = "debug-dl";
  appendDebug(dl, "state", status && status.state);
  appendDebug(dl, "time_valid", status && status.time_valid);
  appendDebug(dl, "degraded", status && status.degraded);
  appendDebug(dl, "mode", status && status.mode);
  appendDebug(dl, "run_status", status && status.run_status);
  if (status && status.source === "owner") {
    for (const key of ["phase", "authority", "global_ready", "eligibility_complete", "admission_eligible"]) {
      appendDebug(dl, key, status[key]);
    }
    appendDebug(dl, "reasons", status.reasons && status.reasons.map(reason => reason.code).join(", "));
  }
  body.appendChild(dl);

  const actions = document.createElement("div");
  actions.className = "debug-actions";
  actions.appendChild(navButton(t("debug_goto"), "#diagnostics"));
  actions.appendChild(navButton(t("debug_change"), "#configuration"));
  body.appendChild(actions);

  el.appendChild(panel);
}

function appendDebug(dl, label, value) {
  const dt = document.createElement("dt");
  dt.textContent = label;
  const dd = document.createElement("dd");
  dd.textContent = value == null ? t("status_unknown") : String(value);
  dl.appendChild(dt);
  dl.appendChild(dd);
}

function navButton(label, hash) {
  const b = document.createElement("button");
  b.type = "button";
  b.className = "link-button";
  b.textContent = label;
  b.addEventListener("click", () => {
    window.location.hash = hash;
  });
  return b;
}
