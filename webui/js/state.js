/* Shared app state + one-shot SSE snapshot polling. */

const state = {
  connected: false,  // A validated, unexpired SSE snapshot is available.
  connection: "connecting",
  snapshot: null,
  status: null,      // /status
  devices: null,     // /devices
  telemetry: null,   // /telemetry/current
  control: null,     // /control
  config: null,      // {watering, schedule, lanes, zones}
  checkrun: null,    // /check-runs
};

const listeners = [];

function subscribe(fn) {
  listeners.push(fn);
  return () => { const index = listeners.indexOf(fn); if (index >= 0) listeners.splice(index, 1); };
}

function notify() {
  for (const fn of [...listeners]) {
    try {
      fn(state);
    } catch (e) {
      /* keep listeners isolated */
    }
  }
}

function setState(patch) {
  Object.assign(state, patch);
  notify();
}

const SNAPSHOT_MAX_AGE_MS = 6000;
let snapshotReceivedAt = null;
let snapshotGeneration = 0;
let snapshotStream = null;
let snapshotRetry = null;
let snapshotDeadline = null;

/* Allow two 30-second polling intervals, independently of SSE freshness. */
const STATUS_MAX_AGE_MS = 60000;
function validBudgetProjection(budget) {
  if (!budget || typeof budget !== "object" || Array.isArray(budget) ||
      typeof budget.tank_known !== "boolean" || typeof budget.uncertain !== "boolean") return false;
  const ul = budget.spendable_ul;
  return typeof ul === "string" && ul.length <= 20 && /^(0|[1-9][0-9]*)$/.test(ul) &&
    (ul.length < 20 || ul <= "18446744073709551615");
}

function currentBudget() {
  const at = state.budgetReceivedAt, now = performance.now();
  return state.connected === true && !document.hidden && typeof at === "number" && Number.isFinite(at) &&
    Number.isFinite(now) && now >= at && now - at < STATUS_MAX_AGE_MS &&
    validBudgetProjection(state.budget) ? state.budget : null;
}
let statusReceivedAt = null;
let statusClock = null;
let statusRevision = 0;
let statusRequestSequence = 0;
let statusRecordedRequestSequence = null;

function recordStatus(status, receivedAt = performance.now(), requestSequence = null) {
  statusRevision++;
  statusReceivedAt = receivedAt;
  statusRecordedRequestSequence = requestSequence;
  // Each response is a full record; absent fields cannot inherit old evidence.
  statusClock = status && Number.isFinite(status.time_epoch_s) && Number.isFinite(status.time_offset_min)
    ? { epoch: status.time_epoch_s, offset: status.time_offset_min } : null;
  setState({ status: Object.assign({}, status) });
}

/* Return the controller's current local time as a Date built from the /status
 * epoch plus the configured fixed offset, ticked by the client monotonic clock.
 * null when /status is stale or the epoch/offset are unavailable. Callers
 * render with UTC getters so the browser timezone never affects the display. */
function statusClockNow() {
  if (!statusClock || statusReceivedAt === null) return null;
  const elapsed = performance.now() - statusReceivedAt;
  if (!Number.isFinite(elapsed) || elapsed < 0 || elapsed >= STATUS_MAX_AGE_MS) return null;
  const localMs = (statusClock.epoch + statusClock.offset * 60) * 1000 + elapsed;
  const date = new Date(localMs);
  return Number.isFinite(date.getTime()) ? date : null;
}

/* A receipt refreshes transport evidence only, never sensor age or permission. */
function snapshotFresh() {
  const age = snapshotReceivedAt === null ? Infinity : performance.now() - snapshotReceivedAt;
  return state.connected && age >= 0 && age < SNAPSHOT_MAX_AGE_MS;
}

function liveHealth() {
  const snap = state.snapshot;
  if (!snapshotFresh() || !snap) return "unknown";
  if (snap.source === "owner") {
    if (!snap.run_available || !snap.readiness_available || snap.state === "unavailable") return "unknown";
    if (snap.phase !== "open" || !snap.authority || !snap.global_ready || snap.reasons.length || snap.state === "inhibited") return "warn";
    return snap.eligibility_complete && snap.admission_eligible && snap.state === "ready" ? "ok" : "unknown";
  }
  return typeof snap.degraded === "boolean" ? (snap.degraded ? "warn" : "ok") : "unknown";
}

function validSnapshot(snap) {
  if (!snap || typeof snap !== "object" || Array.isArray(snap)) return false;
  if (snap.source === "owner") {
    return snap.mode === "owner" && ["unavailable", "inhibited", "eligibility_unknown", "ready"].includes(snap.state) &&
      [null, "bootstrap", "open", "closed", "suspended", "revoked"].includes(snap.phase) &&
      ["run_available", "readiness_available", "authority", "global_ready", "eligibility_complete", "admission_eligible"]
        .every(key => typeof snap[key] === "boolean") &&
      (snap.reasons === null ? !snap.readiness_available : Array.isArray(snap.reasons) &&
        snap.reasons.every(reason => reason && typeof reason.code === "string" && reason.scope === "global"));
  }
  return (snap.source === undefined || snap.source === "legacy") && snap.state === "ready" &&
    ["auto", "slave", "test"].includes(snap.mode) && typeof snap.watering_active === "boolean" &&
    typeof snap.run_status === "string" && (snap.degraded === undefined || typeof snap.degraded === "boolean");
}

/* One-shot SSE is full resnapshot polling, not a replayable event journal.
 * Own reconnection so a silent socket, malformed response or old callback cannot
 * keep a green status or introduce a second polling loop. No command is retried. */
function connectSSE() {
  const generation = ++snapshotGeneration;
  if (snapshotStream) snapshotStream.close();
  clearTimeout(snapshotRetry);
  clearTimeout(snapshotDeadline);
  snapshotStream = null;
  let gotSnapshot = false;
  const reconnect = () => {
    if (generation !== snapshotGeneration) return;
    if (snapshotStream) snapshotStream.close();
    snapshotStream = null;
    clearTimeout(snapshotDeadline);
    if (!gotSnapshot || !snapshotFresh()) {
      setState({ connected: false, connection: "reconnecting" });
    } else setState({ connection: "refreshing" });
    clearTimeout(snapshotRetry);
    snapshotRetry = setTimeout(connectSSE, 2000);
    // The full snapshot must expire even between one-shot reconnects.
    if (snapshotFresh()) snapshotDeadline = setTimeout(() => {
      if (generation === snapshotGeneration) setState({ connected: false, connection: "stale" });
    }, Math.max(0, SNAPSHOT_MAX_AGE_MS - (performance.now() - snapshotReceivedAt)));
  };
  if (!snapshotFresh()) setState({ connected: false, connection: "connecting" });
  snapshotDeadline = setTimeout(() => {
    if (generation !== snapshotGeneration) return;
    setState({ connected: false, connection: "stale" });
    gotSnapshot = false;
    reconnect();
  }, snapshotReceivedAt === null ? SNAPSHOT_MAX_AGE_MS :
    Math.max(0, SNAPSHOT_MAX_AGE_MS - (performance.now() - snapshotReceivedAt)) || SNAPSHOT_MAX_AGE_MS);
  try {
    const es = new EventSource(API + "/events");
    snapshotStream = es;
    es.addEventListener("snapshot", e => {
      if (generation !== snapshotGeneration || snapshotStream !== es) return;
      try {
        const snap = JSON.parse(e.data);
        if (!validSnapshot(snap)) throw new Error("Invalid snapshot");
        gotSnapshot = true;
        snapshotReceivedAt = performance.now();
        clearTimeout(snapshotDeadline);
        snapshotDeadline = setTimeout(() => {
          if (generation !== snapshotGeneration) return;
          setState({ connected: false, connection: "stale" });
          gotSnapshot = false;
          reconnect();
        }, SNAPSHOT_MAX_AGE_MS);
        setState({ connected: true, connection: "live", snapshot: snap });
      } catch (err) {
        gotSnapshot = false;
        setState({ connected: false, connection: "invalid" });
        reconnect();
      }
    });
    es.onerror = reconnect;
  } catch (err) { reconnect(); }
}
