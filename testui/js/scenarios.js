/* Isolated fixture evidence, never a test or control grant for the live owner. */
function bootScenarioJobs() {
  const byId = id => document.getElementById(id);
  const select = byId("s-scenario"), run = byId("s-run"), cancel = byId("s-cancel"), refresh = byId("s-refresh");
  const status = byId("s-job-status"), output = byId("s-job-output"), panel = byId("scenario-panel"), artifact = byId("s-artifact");
  if (!select || !run || !cancel || !refresh || !status || !output || !panel || !artifact) {
    if (run) run.disabled = true;
    const message = byId("status-line"); if (message) message.textContent = "Scenario controls unavailable; reload matching assets.";
    return () => {};
  }
  let disposed = false, sequence = 0, busy = false, known = false, catalog = null, job = null, timer = null;
  let ambiguousAction = false;
  let lastActionError = "";
  let displayedJob = "";
  const controllers = new Set();
  const hex = (value, length) => typeof value === "string" && value.length === length && /^[0-9a-f]+$/.test(value);
  const id = value => typeof value === "string" && /^[A-Za-z0-9_-]{1,96}$/.test(value);
  function controls() {
    run.disabled = busy || !known || !catalog || !catalog.scenarios.some(s => s.id === select.value) || !!job?.active;
    cancel.disabled = busy || !known || !job?.active;
    refresh.disabled = busy;
    select.disabled = busy || !!job?.active;
  }
  async function request(path, payload) {
    const controller = new AbortController(); controllers.add(controller);
    const deadline = setTimeout(() => controller.abort(), 3000);
    try {
      const response = await fetch(API + path, { signal: controller.signal,
        ...(payload === undefined ? {} : { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(payload) }) });
      const data = await response.json();
      if (!response.ok) throw new Error(data.error || "HTTP " + response.status);
      return data;
    } finally { clearTimeout(deadline); controllers.delete(controller); }
  }
  function validate(data, expected) {
    const states = ["idle", "running", "collecting", "cancelling", "passed", "failed", "error", "cancelled", "timed_out"];
    if (!data || data.scope !== "isolated_headless_model" || data.physical_qualification !== false ||
        data.shared_owner_coverage !== false || data.available !== true || !states.includes(data.state) ||
        typeof data.active !== "boolean" || data.progress_known !== false || typeof data.result_verified !== "boolean" ||
        typeof data.output_hex !== "string" || data.output_hex.length > 131072 || data.output_hex.length % 2 ||
        !/^[0-9a-f]*$/.test(data.output_hex) || typeof data.output_truncated !== "boolean" || typeof data.output_incomplete !== "boolean")
      throw new Error("Unsupported or unverified scenario service response");
    if (data.active !== ["running", "collecting", "cancelling"].includes(data.state)) throw new Error("Inconsistent job activity");
    if (data.state === "idle") {
      if (data.job_id !== "" || data.result_verified || expected) throw new Error("Job no longer retained");
      return data;
    }
    if (!/^[0-9a-f]{32}\.[1-9][0-9]{0,19}$/.test(data.job_id || "") || (expected && data.job_id !== expected))
      throw new Error("Job identity mismatch");
    const serial = data.job_id.slice(33);
    if (serial.length === 20 && serial > "18446744073709551615") throw new Error("Invalid job serial");
    const asset = catalog?.scenarios.find(s => s.id === data.scenario_id);
    if (!asset || data.catalog_generation !== catalog.generation || data.fixture_digest !== asset.digest || data.declared_id !== asset.declared_id)
      throw new Error("Job fixture/catalog identity mismatch");
    const verdict = data.state === "passed" || data.state === "failed";
    if (verdict !== data.result_verified || (verdict && (data.output_truncated || data.output_incomplete)) ||
        (data.state === "passed" && data.exit_code !== 0) || (data.state === "failed" && data.exit_code !== 1))
      throw new Error("A complete matching report is required for a verdict");
    return data;
  }
  function render() {
    if (job?.active && job.job_id !== displayedJob) panel.open = true;
    displayedJob = job?.job_id || "";
    status.textContent = job?.job_id ? "Latest service job " + job.job_id + "; isolated fixture " + job.scenario_id + ": " + job.state +
      (job.reason ? " (" + job.reason + ")" : "") + ". Progress is not streamed; no percentage is inferred." :
      "No retained job. Select a registered fixture; this does not exercise the live owner.";
    if (job?.output_hex) {
      const bytes = new Uint8Array(job.output_hex.length / 2);
      for (let i = 0; i < bytes.length; ++i) bytes[i] = parseInt(job.output_hex.slice(i * 2, i * 2 + 2), 16);
      output.textContent = new TextDecoder("utf-8").decode(bytes);
    } else output.textContent = "";
    if (job?.output_truncated || job?.output_incomplete) status.textContent += " Output is truncated/incomplete; no pass is inferred.";
    if (ambiguousAction) status.textContent += " Last request: " + lastActionError +
      ". No successful mutation acknowledgement; readback only, no automatic replay.";
    artifact.hidden = !job?.job_id;
    if (job?.job_id) {
      artifact.href = "data:application/json;charset=utf-8," + encodeURIComponent(JSON.stringify(job, null, 2));
      artifact.download = "scenario-job-" + job.job_id + ".json";
      artifact.textContent = "Download bounded job record";
    }
    controls();
  }
  function failed(error) {
    known = false; output.textContent = ""; artifact.hidden = true;
    status.textContent = "Scenario evidence unavailable: " + error.message + ". Read back before another deliberate action; no automatic rerun.";
    controls();
  }
  function schedule() {
    clearTimeout(timer);
    if (disposed || !known || !job?.active) return;
    timer = setTimeout(async () => {
      if (busy || disposed) { schedule(); return; }
      await readStatus(false); schedule();
    }, 1000);
  }
  async function readStatus(latest) {
    const token = ++sequence, expected = latest ? null : job?.job_id;
    try {
      const data = await request("/scenarios/job" + (expected ? "?id=" + encodeURIComponent(expected) : ""));
      if (disposed || token !== sequence) return;
      job = validate(data, expected); known = true; render();
    } catch (e) { if (!disposed && token === sequence) failed(e); }
  }
  async function reload() {
    if (busy || disposed) return;
    busy = true; known = false; clearTimeout(timer); const token = ++sequence; controls();
    try {
      const data = await request("/scenarios/catalog");
      if (disposed || token !== sequence) return;
      if (data.scope !== "isolated_headless_model" || data.physical_qualification !== false || !hex(data.generation, 64) ||
          !Array.isArray(data.scenarios) || !data.scenarios.length || data.scenarios.length > 128)
        throw new Error("No supported registered fixture catalog");
      const ids = new Set();
      for (const entry of data.scenarios) {
        if (!id(entry.id) || !id(entry.declared_id) || !id(entry.config) || !hex(entry.digest, 64) || ids.has(entry.id) ||
            !Number.isSafeInteger(entry.duration_ms) || entry.duration_ms < 0 || entry.duration_ms > 120000 ||
            !Number.isInteger(entry.assertions) || entry.assertions < 1 || entry.assertions > 128)
          throw new Error("Invalid fixture identity");
        ids.add(entry.id);
      }
      catalog = data;
      const selected = select.value; select.innerHTML = "";
      const placeholder = document.createElement("option"); placeholder.value = ""; placeholder.textContent = "Select registered fixture"; select.appendChild(placeholder);
      for (const entry of data.scenarios) {
        const option = document.createElement("option"); option.value = entry.id;
        option.textContent = entry.id + " (" + entry.declared_id + ", " + entry.duration_ms + " virtual ms)"; select.appendChild(option);
      }
      select.value = ids.has(selected) ? selected : "";
      await readStatus(true);
    } catch (e) { if (!disposed && token === sequence) { catalog = null; failed(e); } }
    finally { if (!disposed) { busy = false; controls(); schedule(); } }
  }
  run.onclick = async () => {
    if (run.disabled || busy || disposed) return;
    const selected = catalog.scenarios.find(s => s.id === select.value);
    if (!selected) return;
    busy = true; known = false; clearTimeout(timer); const token = ++sequence; controls(); panel.open = true;
    try {
      const data = await request("/scenarios/run", { scenario_id: selected.id, catalog_generation: catalog.generation });
      if (disposed || token !== sequence) return;
      if (data.scenario_id !== selected.id || data.fixture_digest !== selected.digest) throw new Error("Requested fixture did not match result");
      job = validate(data); known = true; ambiguousAction = false; lastActionError = ""; render();
    } catch (e) {
      if (!disposed && token === sequence) { ambiguousAction = true; lastActionError = e.message; failed(e); await readStatus(true); }
    } finally { if (!disposed) { busy = false; controls(); schedule(); } }
  };
  cancel.onclick = async () => {
    if (cancel.disabled || busy || disposed) return;
    const expected = job.job_id; busy = true; clearTimeout(timer); const token = ++sequence; controls();
    try {
      const data = await request("/scenarios/cancel", { job_id: expected });
      if (disposed || token !== sequence) return;
      job = validate(data, expected); known = true; ambiguousAction = false; lastActionError = ""; render();
    } catch (e) { if (!disposed && token === sequence) { ambiguousAction = true; lastActionError = e.message; failed(e); await readStatus(false); } }
    finally { if (!disposed) { busy = false; controls(); schedule(); } }
  };
  refresh.onclick = reload;
  select.onchange = controls;
  const dispose = () => { disposed = true; ++sequence; clearTimeout(timer); for (const c of controllers) c.abort(); };
  window.addEventListener("beforeunload", dispose);
  controls(); void reload();
  return dispose;
}
