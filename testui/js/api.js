/* Simulator UI API client (plain globals; loaded first). */

const API = "/api/v1";

/* Shared app state: the last topology snapshot + the current selection. */
const store = {
  topology: null,
  topologyRevision: null,
  topologyApplySeq: 0,
  selection: null,
  fixtureReady: false,
  fixtureReadAt: 0,
  fixtureEpoch: 0,
  fixtureBusy: false,
  fixtureNotice: "",
  fixtureBlockReason: "Simulator topology has not been read yet",
  engineGeneration: null,
};

// Local freshness is not a product authority grant or a server revision token.
const FIXTURE_MAX_AGE_MS = 3500;
const TOPOLOGY_REVISION = /^[0-9a-f]{16}$/;
const fixtureDisabled = new WeakMap();

/* A server revision is valid evidence only as a non-empty lowercase hex token. */
function topologyRevision(topo) {
  return topo && typeof topo.revision === "string" &&
    TOPOLOGY_REVISION.test(topo.revision) ? topo.revision : null;
}

/* A response is late when a newer apply completed after this read started. */
function lateTopologyRead(readApplySeq, revision) {
  return readApplySeq !== store.topologyApplySeq &&
    revision !== store.topologyRevision;
}

function fixtureGateReason() {
  if (store.fixtureBusy) {
    return "a simulator mutation is in flight; waiting for topology readback";
  }
  if (!store.fixtureReady) {
    return store.fixtureBlockReason || "simulator topology is not connected";
  }
  if (performance.now() - store.fixtureReadAt >= FIXTURE_MAX_AGE_MS) {
    return "simulator topology snapshot is stale; resnapshot required";
  }
  return "";
}

function fixtureWritable() {
  return fixtureGateReason() === "";
}

function syncFixtureControls() {
  const writable = fixtureWritable();
  document.querySelectorAll(
    '#toolbar button[id^="c-"], #c-speed, #t-physical, #t-save, #t-load, #tree .mini, ' +
    '#properties input, #properties select, #properties button'
  ).forEach((el) => {
    if (!writable) {
      if (!fixtureDisabled.has(el)) fixtureDisabled.set(el, el.disabled);
      el.disabled = true;
    } else if (fixtureDisabled.has(el)) {
      el.disabled = fixtureDisabled.get(el);
      fixtureDisabled.delete(el);
    }
  });
}

function invalidateFixture(reason) {
  store.fixtureReady = false;
  if (reason) store.fixtureBlockReason = reason;
  ++store.fixtureEpoch;
  // Discard drafts rather than applying a pre-disconnect edit on reconnection.
  if (typeof renderProperties === "function") renderProperties();
  syncFixtureControls();
}

function observeEngineGeneration(generation) {
  if (!Number.isSafeInteger(generation)) return;
  const previous = store.engineGeneration;
  store.engineGeneration = generation;
  if (previous == null || previous === generation) return;
  invalidateFixture("simulator generation changed; resnapshot required before editing");
  setStatus("Simulator generation changed; fixture actions disabled until readback");
}

function setStatus(t) {
  const el = document.getElementById("status-line");
  if (el) {
    el.textContent = t + (store.fixtureNotice ? "; " + store.fixtureNotice : "");
  }
}

async function getJson(path) {
  const controller = new AbortController();
  const deadline = setTimeout(() => controller.abort(), 3000);
  try {
    const r = await fetch(API + path, { signal: controller.signal, cache: "no-store" });
    if (!r.ok) {
      throw new Error("HTTP " + r.status + " " + (r.statusText || ""));
    }
    return await r.json();
  } finally {
    clearTimeout(deadline);
  }
}

async function postJson(path, body) {
  const blocked = fixtureGateReason();
  if (blocked) {
    if (!store.fixtureBusy) invalidateFixture(blocked);
    setStatus("Simulator fixture actions disabled: " + blocked);
    throw new Error("Simulator fixture is disconnected, stale or awaiting readback (" + blocked + "); action not sent");
  }
  store.fixtureBusy = true;
  invalidateFixture("simulator mutation submitted; topology readback required before more edits");
  const attemptEpoch = store.fixtureEpoch;
  const controller = new AbortController();
  const deadline = setTimeout(() => controller.abort(), 3000);
  try {
    const r = await fetch(API + path, {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify(body),
      signal: controller.signal,
    });
    if (!r.ok) {
      throw new Error("HTTP " + r.status + " " + (r.statusText || ""));
    }
    const result = await r.json();
    if (attemptEpoch !== store.fixtureEpoch) {
      store.fixtureNotice = "Simulator response arrived after the fixture state changed; readback required, no automatic replay";
    } else {
      store.fixtureNotice = "Simulator request acknowledged; topology readback required (not product acceptance)";
    }
    return result;
  } catch (e) {
    store.fixtureNotice = "Simulator mutation not acknowledged; outcome may be unknown. Readback only; no automatic replay";
    throw e;
  } finally {
    clearTimeout(deadline);
    store.fixtureBusy = false;
    syncFixtureControls();
  }
}

function report(e) {
  console.error(e);
}
