/* HelpPopover: contextual help text attached to a trigger (no emoji). */

function helpButton() {
  const b = document.createElement("button");
  b.type = "button";
  b.className = "help-button";
  b.setAttribute("aria-label", t("config_help"));
  b.textContent = "?";
  return b;
}

function attachHelp(triggerEl, text) {
  triggerEl.addEventListener("click", () => {
    closeHelpPopover();
    const pop = document.createElement("div");
    pop.className = "help-popover";
    pop.setAttribute("role", "tooltip");
    pop.textContent = text;
    document.body.appendChild(pop);
    const r = triggerEl.getBoundingClientRect();
    pop.style.position = "absolute";
    pop.style.left = (r.left + window.scrollX) + "px";
    pop.style.top = (r.bottom + window.scrollY + 4) + "px";

    const close = (ev) => {
      if (ev.type === "keydown" && ev.key !== "Escape") {
        return;
      }
      pop.remove();
      document.removeEventListener("click", close);
      document.removeEventListener("keydown", close);
    };
    setTimeout(() => {
      document.addEventListener("click", close);
      document.addEventListener("keydown", close);
    }, 0);
  });
}

function closeHelpPopover() {
  const open = document.querySelectorAll(".help-popover");
  for (const p of open) {
    p.remove();
  }
}
