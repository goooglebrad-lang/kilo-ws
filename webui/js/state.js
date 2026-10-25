/* Shared app state + one-shot SSE snapshot polling. */

const state = {
  connected: false,  // SSE snapshot received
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
}

function notify() {
  for (const fn of listeners) {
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

/* The host emits a single snapshot per (re)connect; the browser re-opens the
 * stream every 2 s on error/close so "live" refresh is reconnect-driven. */
function connectSSE() {
  const es = new EventSource(API + "/events");
  let gotSnapshot = false;
  es.addEventListener("snapshot", (e) => {
    try {
      const snap = JSON.parse(e.data);
      gotSnapshot = true;
      setState({
        connected: true,
        status: Object.assign({}, state.status, {
          state: snap.state,
          mode: snap.mode,
          watering_active: snap.watering_active,
          run_status: snap.run_status,
        }),
      });
    } catch (err) {
      /* ignore malformed snapshot */
    }
  });
  es.onerror = () => {
    es.close();
    if (!gotSnapshot) {
      setState({ connected: false });
    }
    setTimeout(connectSSE, 2000);
  };
}
