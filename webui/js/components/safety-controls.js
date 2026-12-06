/* Shell protection is independent of route forms, admission and SSE readiness. */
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
  abort.type = "button"; abort.textContent = "ABORT ALL";
  abort.setAttribute("aria-describedby", "safety-abort-scope");
  actions.appendChild(abort);
  const stop = document.createElement("button");
  stop.type = "button"; stop.textContent = "STOP exact operation"; stop.disabled = true;
  stop.setAttribute("aria-describedby", "safety-stop-limit");
  actions.appendChild(stop);
  const details = add("details");
  add("summary", "Safety information", details);
  const scope = add("p", "ABORT ALL requests global protection and suspends control. It does not confirm physical isolation or re-enable watering.", details);
  scope.id = "safety-abort-scope";
  const limit = add("p", "Exact-target STOP unavailable here: the existing STOP API accepts only an ID, without an atomic owner-identity check. No operation is selected or automatically retargeted.", details);
  limit.id = "safety-stop-limit";
  const live = add("p", undefined, details); live.setAttribute("role", "status");
  const feedback = add("p"); feedback.setAttribute("role", "status");
  const update = () => {
    if (disposed) return;
    live.textContent = snapshotFresh() && state.snapshot && state.snapshot.source === "owner"
      ? "Owner transport observation is current; it is not proof of physical isolation."
      : "Owner observation is stale or unavailable. ABORT ALL can still be attempted; delivery is not assured.";
    abort.disabled = busy;
  };
  abort.addEventListener("click", async () => {
    if (busy || disposed) return;
    busy = true; update();
    feedback.textContent = "Dispatching ABORT ALL. Physical isolation is unconfirmed.";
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
        feedback.textContent = "ABORT ALL accepted; completion pending. Physical isolation is unconfirmed. Control must not be automatically re-enabled.";
      } else if (diagnostic && body.error === "abort_incomplete") {
        feedback.textContent = "ABORT ALL incomplete: dispatched=" + body.abort_requested +
          ", control_suspended=" + body.control_suspended + ", durable_result=" + body.durable_result +
          ". Protection or persistence is incomplete; physical isolation is unconfirmed.";
      } else throw new Error("unconfirmed");
    } catch (error) {
      if (!disposed) feedback.textContent = "ABORT ALL outcome unknown. The request may have reached the controller; physical isolation is unconfirmed. Use the site's approved local or manual isolation procedure. No automatic retry. A further attempt requires another deliberate click.";
    } finally {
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
