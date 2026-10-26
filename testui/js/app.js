/* Boot + toolbar wiring + polling. */

function syncControls(topo) {
  const physical = document.getElementById("t-physical");
  if (physical) {
    physical.checked = !!topo.physical_sim;
  }
}

async function refresh() {
  try {
    const topo = await getJson("/topology");
    store.topology = topo;
    setStatus("connected");
    syncControls(topo);
    renderTree(topo);
    renderProperties();
  } catch (e) {
    setStatus("unreachable: " + e.message);
  }
}

async function poll() {
  try {
    const topo = await getJson("/topology");
    store.topology = topo;
    setStatus("connected");
    syncControls(topo);
    renderTree(topo);
    const active = document.activeElement;
    const editing = active && document.getElementById("properties").contains(active);
    if (!editing) {
      renderProperties();
    }
  } catch (e) {
    setStatus("unreachable: " + e.message);
  }
}

function renderSimClock(nowUs) {
  const el = document.getElementById("sim-clock");
  if (!el) {
    return;
  }
  const d = new Date(Math.floor(nowUs / 1000));
  const pad = (n, w) => String(n).padStart(w, "0");
  el.textContent =
    d.getUTCFullYear() + "-" + pad(d.getUTCMonth() + 1, 2) + "-" + pad(d.getUTCDate(), 2) +
    " " + pad(d.getUTCHours(), 2) + ":" + pad(d.getUTCMinutes(), 2) + ":" + pad(d.getUTCSeconds(), 2);
}

async function loadEngine() {
  try {
    const j = await getJson("/engine");
    renderSimClock(j.now_us);
    const el = document.getElementById("engine-status");
    if (el) {
      el.textContent = "paused: " + j.paused + " \u00b7 steps: " + j.steps +
        " \u00b7 generation: " + j.generation;
    }
  } catch (e) {
    /* engine read is best-effort */
  }
}

function control(action, extra) {
  return postJson("/control", Object.assign({ action: action }, extra || {}))
    .then(() => {
      if (action === "reset") {
        refresh();
      }
      loadEngine();
    })
    .catch((e) => {
      setStatus("control failed: " + e.message);
      report(e);
    });
}

function setSpeed(mult) {
  const speed = document.getElementById("c-speed");
  if (speed) {
    speed.value = String(mult);
  }
  control("speed", { speed: Math.round(mult * 1000) });
}

function boot() {
  document.getElementById("c-pause").onclick = () => control("pause");
  document.getElementById("c-resume").onclick = () => control("resume");
  document.getElementById("c-step").onclick = () => control("step");
  document.getElementById("c-reset").onclick = () => control("reset");

  const speed = document.getElementById("c-speed");
  speed.addEventListener("change", () => control("speed", { speed: Math.round(+speed.value * 1000) }));

  document.getElementById("c-speed-x1").onclick = () => setSpeed(1);
  document.getElementById("c-speed-x2").onclick = () => setSpeed(2);
  document.getElementById("c-speed-x10").onclick = () => setSpeed(10);
  document.getElementById("c-speed-x20").onclick = () => setSpeed(20);

  const physical = document.getElementById("t-physical");
  physical.addEventListener("change", () => {
    postJson("/topology/settings", { physical_sim: physical.checked })
      .then(() => refresh())
      .catch((e) => {
        setStatus("settings failed: " + e.message);
        report(e);
      });
  });

  document.getElementById("t-save").onclick = () => {
    postJson("/topology/save", {})
      .then(() => setStatus("topology saved"))
      .catch((e) => {
        setStatus("save failed: " + e.message);
        report(e);
      });
  };

  document.getElementById("t-load").onclick = () => {
    postJson("/topology/load", {})
      .then(() => {
        setStatus("topology loaded");
        refresh();
      })
      .catch((e) => {
        setStatus("load failed: " + e.message);
        report(e);
      });
  };

  document.getElementById("s-run").onclick = () => {
    postJson("/scenarios/run", {})
      .then((j) => setStatus("scenario ok: " + j.ok))
      .catch((e) => {
        setStatus("scenario failed: " + e.message);
        report(e);
      });
  };

  refresh();
  loadEngine();
  setInterval(poll, 1000);
  setInterval(loadEngine, 1000);
}

boot();
