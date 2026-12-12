/* Shell protection is independent of route forms, admission and SSE readiness. */
const safetyAbort = { generation: 0, pending: 0, listeners: new Set() };
function beginSafetyAbort() {
  ++safetyAbort.generation;
  ++safetyAbort.pending;
  const notify = () => {
    for (const listener of safetyAbort.listeners) {
      // A broken observer must never prevent the protective request.
      try { listener(); } catch (error) { console.error(error); }
    }
  };
  notify();
  return () => { --safetyAbort.pending; notify(); };
}

function renderSafetyControls(root) {
  let busy = false, disposed = false, controller = null, deadline = null;
  const add = (tag, text, parent = root) => {
    const node = document.createElement(tag);
    if (text !== undefined) node.textContent = text;
    parent.appendChild(node);
    return node;
  };
  const actions = add("div"); actions.className = "safety-actions";
  const abort = document.createElement("button");
  abort.type = "button"; abort.textContent = t("safety_abort");
  abort.setAttribute("aria-describedby", "safety-abort-scope");
  actions.appendChild(abort);
  const details = add("details");
  add("summary", t("safety_information"), details);
  const scope = add("p", t("safety_abort_scope"), details);
  scope.id = "safety-abort-scope";
  const live = add("p", undefined, details); live.setAttribute("role", "status");
  const feedback = add("p"); feedback.setAttribute("role", "status");
  const update = () => {
    if (disposed) return;
    live.textContent = snapshotFresh() && state.snapshot && state.snapshot.source === "owner"
      ? t("safety_live_current") : t("safety_live_stale");
    abort.disabled = busy;
  };
  abort.addEventListener("click", async () => {
    if (busy || disposed) return;
    const finishAbort = beginSafetyAbort();
    busy = true; update();
    feedback.textContent = t("safety_dispatching");
    controller = new AbortController();
    const active = controller;
    // Bound the entire response, not just receipt of HTTP headers. Never replay a POST.
    const timeout = new Promise((resolve, reject) => {
      deadline = setTimeout(() => { active.abort(); reject(new Error("timeout")); }, 3000);
    });
    try {
      const { response, body } = await Promise.race([timeout, (async () => {
        const response = await fetch(API + "/operations/abort", {
          method: "POST", headers: { "Content-Type": "application/json" },
          body: "{}", signal: active.signal, cache: "no-store", redirect: "error",
        });
        const body = await response.json();
        return { response, body };
      })()]);
      if (disposed) return;
      const diagnostic = body && body.completion === "pending" &&
        ["abort_requested", "control_suspended", "recovery_required", "recovery_commands_pending", "ready", "durable"]
          .every(key => typeof body[key] === "boolean") && Number.isInteger(body.durable_result);
      if (response.ok && diagnostic && body.abort_requested && body.control_suspended && body.durable_result === 0) {
        feedback.textContent = t("safety_accepted");
      } else if (diagnostic && body.error === "abort_incomplete") {
        feedback.textContent = t("safety_incomplete_prefix") + body.abort_requested +
          ", control_suspended=" + body.control_suspended + ", durable_result=" + body.durable_result +
          t("safety_incomplete_suffix");
      } else throw new Error("unconfirmed");
    } catch (error) {
      if (!disposed) feedback.textContent = t("safety_unknown");
    } finally {
      finishAbort();
      clearTimeout(deadline); deadline = null; controller = null; busy = false;
      update();
    }
  });
  const unsubscribe = subscribe(update);
  update();
  return () => {
    if (disposed) return;
    disposed = true; unsubscribe(); clearTimeout(deadline);
    if (controller) controller.abort();
    root.textContent = "";
  };
}
