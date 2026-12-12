/* Local, nonmodal contextual help. */
let activeHelp = null;
let helpId = 0;

function helpButton(labelKey, suffix = "") {
  const b = document.createElement("button");
  b.type = "button";
  b.className = "help-button";
  b.setAttribute("data-help-label-key", labelKey || "config_help");
  b.setAttribute("data-help-label-suffix", suffix);
  b.setAttribute("aria-label", t(labelKey || "config_help") + suffix);
  b.textContent = "?";
  return b;
}

function refreshHelpLocale() {
  closeHelpPopover();
  for (const button of document.querySelectorAll("[data-help-label-key]")) {
    button.setAttribute("aria-label", t(button.getAttribute("data-help-label-key")) +
      (button.getAttribute("data-help-label-suffix") || ""));
  }
}

function attachHelp(triggerEl, text) {
  triggerEl.addEventListener("click", () => {
    const wasOpen = activeHelp && activeHelp.trigger === triggerEl;
    closeHelpPopover();
    if (wasOpen || !triggerEl.isConnected) return;

    const pop = document.createElement("div");
    pop.className = "help-popover";
    pop.id = "help-popover-" + (++helpId);
    pop.setAttribute("role", "tooltip");
    pop.textContent = typeof text === "function" ? text() : text;
    triggerEl.insertAdjacentElement("afterend", pop);
    const described = triggerEl.getAttribute("aria-describedby");
    triggerEl.setAttribute("aria-describedby", [described, pop.id].filter(Boolean).join(" "));
    const onClick = ev => {
      if (!triggerEl.contains(ev.target) && !pop.contains(ev.target)) closeHelpPopover();
    };
    const onKey = ev => {
      if (ev.key === "Escape" || ev.key === "Esc") closeHelpPopover();
    };
    const onFocusOut = () => closeHelpPopover();
    const observer = new MutationObserver(() => {
      if (!triggerEl.isConnected || !pop.isConnected) closeHelpPopover();
    });
    activeHelp = { trigger: triggerEl, pop, onClick, onKey, onFocusOut, observer };
    document.addEventListener("click", onClick);
    document.addEventListener("keydown", onKey);
    triggerEl.addEventListener("focusout", onFocusOut);
    observer.observe(document.body, { childList: true, subtree: true });
  });
}

function closeHelpPopover() {
  if (!activeHelp) return;
  const { trigger, pop, onClick, onKey, onFocusOut, observer } = activeHelp;
  activeHelp = null;
  observer.disconnect();
  document.removeEventListener("click", onClick);
  document.removeEventListener("keydown", onKey);
  trigger.removeEventListener("focusout", onFocusOut);
  const ids = (trigger.getAttribute("aria-describedby") || "").split(/\s+/).filter(id => id && id !== pop.id);
  if (ids.length) trigger.setAttribute("aria-describedby", ids.join(" "));
  else trigger.removeAttribute("aria-describedby");
  pop.remove();
}
