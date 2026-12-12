/* Owner queue inspection. No automatic mount and no generic STOP fallback. */
function renderOwnerQueue(root) {
  const TTL = 5000, DEADLINE = 3000, MAX_BODY = 6144;
  const card = document.createElement("div");
  card.className = "config-card";
  root.appendChild(card);
  let disposed = false, generation = 0, timer = null, request = null;
  let snapshot = null, acquiredAt = -Infinity, selected = null, writing = false;
  let mutationBlocked = false, reviewFocused = false;
  let source = null, sourceAt = -Infinity, message = "";
  let lastNow = performance.now();
  let browserRegressed = false;
  let heading = null;
  const retiredRuns = new Set();
  const intent = row => JSON.stringify(Object.fromEntries(Object.entries(row)
    .filter(([key]) => key !== "remaining_at_observation_us" && key !== "deadline_reached")));
  const add = (parent, tag, text) => {
    const node = document.createElement(tag);
    if (text !== undefined) node.textContent = text;
    parent.appendChild(node);
    return node;
  };
  const button = (parent, key, action) => {
    const node = add(parent, "button", t(key));
    node.type = "button";
    node.addEventListener("click", action);
    return node;
  };
  const visible = () => !disposed && !document.hidden;
  const live = () => visible() && snapshotFresh() && state.snapshot && state.snapshot.source === "owner";
  const fresh = () => {
    const now = performance.now();
    if (now < lastNow) browserRegressed = true;
    lastNow = now;
    return !browserRegressed && live() && snapshot && now >= acquiredAt && now - acquiredAt < TTL;
  };
  const cancellable = () => fresh() && !request && !writing && !mutationBlocked && snapshot.store_ready && !snapshot.store_fenced &&
    snapshot.run_owned && snapshot.run_token !== "0" && !snapshot.run_frozen && !snapshot.run_revoked &&
    !snapshot.control_suspended && !snapshot.recovery_required && !snapshot.recovery_commands_pending;
  const clearTimer = () => { clearTimeout(timer); timer = null; };
  const invalidate = () => { acquiredAt = -Infinity; selected = null; };
  const bounded = async (path, body) => {
    const controller = new AbortController();
    request = controller;
    clearTimer();
    const started = performance.now(), expires = fresh() ? Math.max(0, TTL - (started - acquiredAt)) : Infinity;
    timer = setTimeout(() => {
      if (expires < DEADLINE) {
        invalidate(); if (!disposed) draw();
        timer = setTimeout(() => controller.abort(), Math.max(0, DEADLINE - (performance.now() - started)));
      } else controller.abort();
    }, Math.min(DEADLINE, expires));
    try {
      const aborted = new Promise((resolve, reject) => controller.signal.addEventListener("abort",
        () => reject(new Error("unavailable")), { once: true }));
      return await Promise.race([aborted, (async () => {
        const response = await fetch(API + path, { signal: controller.signal, cache: "no-store",
          ...(body === undefined ? {} : { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(body) }) });
        // Require a bounded byte stream, including for errors. Header-only timeouts are insufficient.
        if (!response.body || !response.body.getReader) throw new Error("unavailable");
        const reader = response.body.getReader(), chunks = [];
        let size = 0;
        try {
          while (true) {
            const chunk = await reader.read();
            if (chunk.done) break;
            size += chunk.value.byteLength;
            if (size > MAX_BODY) { controller.abort(); throw new Error("unavailable"); }
            chunks.push(chunk.value);
          }
        } finally { reader.releaseLock(); }
        const bytes = new Uint8Array(size);
        let offset = 0;
        for (const chunk of chunks) { bytes.set(chunk, offset); offset += chunk.byteLength; }
        const value = JSON.parse(new TextDecoder("utf-8", { fatal: true }).decode(bytes));
        if (!response.ok) { const error = new Error("http"); error.status = response.status; error.body = value; throw error; }
        return value;
      })()]);
    } finally {
      if (request === controller) { request = null; clearTimer(); }
    }
  };
  const schedule = () => {
    if (request || writing) return;
    clearTimer();
    if (!live()) return;
    // One timer serves polling and freshness expiry, never a countdown.
    timer = setTimeout(() => { timer = null; refresh(); }, fresh() ? Math.min(2000,
      TTL - (performance.now() - acquiredAt)) : 2000);
  };
  const observe = (value, started) => {
    const now = performance.now();
    if (browserRegressed || now < lastNow || now < started) { browserRegressed = true; throw new Error("clock"); }
    lastNow = now;
    if (!value.monotonic_valid) { invalidate(); return; }
    const sample = BigInt(value.observed_at_us);
    const identity = value.authority + ":" + value.run_token + ":" + value.boot_id;
    if (retiredRuns.has(identity)) throw new Error("run");
    if (source && source.identity !== identity) {
      if (retiredRuns.size >= 16) throw new Error("run");
      retiredRuns.add(source.identity);
      source = null; selected = null;
    }
    if (source) {
      if (source.regressed || sample < source.sample) { source.regressed = true; throw new Error("source"); }
      const delta = sample - source.sample;
      // Tiny/repeated source advances cannot rejuvenate an old observation.
      sourceAt = Math.min(started, sourceAt + Number(delta > 9007199254740991n ? 9007199254740991n : delta) / 1000);
    } else sourceAt = started;
    source = { identity, sample };
    acquiredAt = Math.min(started, sourceAt);
  };
  const refresh = async () => {
    if (!live() || request || writing) return;
    if (!fresh()) { invalidate(); draw(); }
    const seq = ++generation, started = performance.now();
    try {
      const value = await bounded("/operations/queue");
      if (!visible() || seq !== generation || !live()) return;
      ownerQueueValidate(value);
      observe(value, started);
      if (selected && (value.authority !== selected.authority || value.run_token !== selected.run_token ||
          value.boot_id !== selected.boot_id ||
          !value.waiting.some(row => intent(row) === selected.row))) selected = null;
      snapshot = value;
      if (!fresh()) invalidate();
    } catch (error) {
      if (disposed || seq !== generation) return;
      invalidate();
    } finally {
      if (!disposed) { if (seq === generation) draw(); schedule(); }
    }
  };
  const cancel = async expected => {
    if (!cancellable() || selected !== expected || !expected.acknowledged ||
        !snapshot.waiting.some(row => intent(row) === expected.row)) return;
    const seq = ++generation;
    const body = { authority: expected.authority, id: expected.id };
    writing = true; invalidate(); message = "owner_queue_pending"; draw();
    try {
      const result = await bounded("/operations/cancel-queued", body);
      if (disposed || seq !== generation) return;
      if (!result || result.authority !== body.authority || result.id !== body.id ||
          result.queued_cancellation !== "committed" || result.physical_isolation_confirmed !== false) throw new Error("ambiguous");
      message = "owner_queue_cancelled";
    } catch (error) {
      if (disposed || seq !== generation) return;
      message = error.status === 409 && error.body && error.body.error === "not_queued" ? "owner_queue_not_queued" :
        error.status === 409 && error.body && error.body.error === "owner_changed" ? "owner_queue_owner_changed" : "owner_queue_ambiguous";
      if (message === "owner_queue_ambiguous") mutationBlocked = true;
    } finally {
      writing = false;
      if (!disposed && seq === generation) { draw(); refresh(); }
      else if (!disposed) { draw(); schedule(); }
    }
  };
  const focusHeading = () => {
    if (heading && typeof heading.focus === "function") heading.focus();
  };
  const dismissReview = () => {
    selected = null;
    draw();
    // The invoking review button is re-rendered, so fall back to a safe heading.
    focusHeading();
  };
  const draw = () => {
    card.textContent = "";
    heading = add(card, "h3", t("owner_queue_title"));
    heading.setAttribute("tabindex", "-1");
    heading.tabIndex = -1;
    add(card, "p", t("owner_queue_notice"));
    const status = add(card, "p", t(fresh() ? "owner_queue_fresh" : "owner_queue_unavailable"));
    status.className = fresh() ? "status-warn" : "error";
    status.setAttribute("role", "status");
    if (message) { const feedback = add(card, "p", t(message)); feedback.setAttribute("role", "status"); }
    const reload = button(card, "owner_queue_refresh", () => { if (!request && !writing && live()) { selected = null; refresh(); } });
    reload.disabled = !live() || !!request || writing;
    if (!snapshot) return;
    const meta = Object.fromEntries(["source", "read_only", "permission", "authority", "run_token", "boot_id", "observed_at_us",
      "effective_revision", "clock_generation", "time_basis", "civil_time_basis", "observed_fixed_offset_min", "clock_valid",
      "monotonic_valid", "waiting_capacity", "durable_live_capacity", "waiting_count", "durable_live_count", "store_ready", "store_fenced",
      "run_owned", "run_frozen", "run_revoked", "control_suspended", "recovery_required", "recovery_commands_pending"].map(key => [key, snapshot[key]]));
    const raw = (parent, value) => {
      const node = add(parent, "pre", JSON.stringify(value, null, 2));
      node.style.whiteSpace = "pre-wrap"; node.style.overflowWrap = "anywhere";
    };
    raw(card, meta);
    const rowView = (row, waiting) => {
      const group = add(card, "div"); group.className = "config-card";
      add(group, "h4", t(waiting ? "owner_queue_waiting" : "owner_queue_active") + (waiting ? " #" + row.position : ""));
      raw(group, Object.fromEntries(["id", "zone_id", "pc_serial", "vc_serial", "outlet", "trigger", "requested_ul", "effective_revision",
        "position", "phase", "deadline_us", "not_before_us", "window_close_us", "civil_open_epoch_s", "civil_close_epoch_s",
        "deadline_reached", "remaining_at_observation_us"].map(key => [key, row[key]])));
      if (waiting) {
        const review = button(group, "owner_queue_cancel", () => {
          if (!cancellable() || !snapshot.waiting.some(current => intent(current) === intent(row))) return;
          selected = { id: row.id, authority: snapshot.authority, run_token: snapshot.run_token,
            boot_id: snapshot.boot_id, row: intent(row), acknowledged: false };
          reviewFocused = true;
          draw();
        });
        review.disabled = !cancellable();
      }
    };
    if (snapshot.active) rowView(snapshot.active, false);
    else add(card, "p", t("owner_queue_active") + ": " + t("owner_queue_none"));
    add(card, "h4", t("owner_queue_waiting"));
    snapshot.waiting.forEach(row => rowView(row, true));
    if (!snapshot.waiting.length) add(card, "p", t("owner_queue_none"));
    if (!selected || !cancellable()) { selected = null; return; }
    const expected = selected, confirmation = add(card, "fieldset");
    confirmation.className = "config-card";
    add(confirmation, "legend", t("owner_queue_confirm"));
    const row = JSON.parse(expected.row);
    add(confirmation, "p", "id=" + expected.id + " | zone_id=" + row.zone_id + " | authority=" + expected.authority);
    add(confirmation, "p", t("owner_queue_consequences"));
    const label = add(confirmation, "label"); label.className = "field";
    const ack = add(label, "input"); ack.type = "checkbox"; ack.checked = expected.acknowledged;
    add(label, "span", t("owner_queue_ack"));
    // A new selection starts unchecked; observation-only updates preserve its acknowledgement.
    const confirm = button(confirmation, "owner_queue_confirm", () => {
      if (ack.checked && selected === expected) cancel(expected);
    });
    confirm.disabled = !expected.acknowledged;
    ack.addEventListener("change", () => {
      expected.acknowledged = ack.checked === true;
      confirm.disabled = !expected.acknowledged || !cancellable() || selected !== expected;
    });
    const dismiss = button(confirmation, "owner_queue_dismiss", dismissReview);
    confirmation.addEventListener("keydown", event => {
      if (event.key === "Escape" || event.key === "Esc") {
        if (event.preventDefault) event.preventDefault();
        if (event.stopPropagation) event.stopPropagation();
        dismissReview();
      }
    });
    if (reviewFocused) {
      reviewFocused = false;
      if (typeof dismiss.focus === "function") dismiss.focus();
    }
  };
  const changed = () => {
    if (disposed) return;
    if (!live()) {
      if (writing) { message = "owner_queue_ambiguous"; mutationBlocked = true; }
      ++generation; invalidate(); clearTimer();
      if (request) request.abort();
      draw();
    } else { if (!fresh()) { invalidate(); draw(); refresh(); } else if (timer === null) schedule(); }
  };
  const unsubscribe = subscribe(changed);
  document.addEventListener("visibilitychange", changed);
  draw();
  refresh();
  return () => {
    if (disposed) return;
    disposed = true; ++generation; invalidate(); clearTimer();
    if (request) request.abort();
    unsubscribe(); document.removeEventListener("visibilitychange", changed); card.remove();
  };
}

function ownerQueueValidate(value) {
  const object = v => v !== null && typeof v === "object" && !Array.isArray(v);
  const decimal = (v, max = 18446744073709551615n) => typeof v === "string" && /^(0|[1-9][0-9]{0,19})$/.test(v) && BigInt(v) <= max;
  const integer = (v, max) => Number.isSafeInteger(v) && v >= 0 && v <= max;
  const time = v => v === null || typeof v === "string" && /^(0|[1-9][0-9]{0,18}|-[1-9][0-9]{0,18})$/.test(v) &&
    BigInt(v) >= -9223372036854775808n && BigInt(v) <= 9223372036854775806n;
  const fail = () => { throw new Error("Invalid owner queue"); };
  if (!object(value) || value.source !== "owner" || value.read_only !== true || value.permission !== false ||
      typeof value.authority !== "string" || !/^[a-f0-9]{32}$/.test(value.authority) || /^0{32}$/.test(value.authority) ||
      !["run_token", "effective_revision", "clock_generation"].every(key => decimal(value[key])) ||
      !integer(value.boot_id, 4294967295) || !time(value.observed_at_us) ||
      value.time_basis !== "live_owner_run_monotonic_us_not_utc" || value.civil_time_basis !== "original_local_calendar_epoch_s_not_utc" ||
      !Number.isInteger(value.observed_fixed_offset_min) || Math.abs(value.observed_fixed_offset_min) > 1439 ||
      !["clock_valid", "monotonic_valid", "store_ready", "store_fenced", "run_owned", "run_frozen", "run_revoked",
        "control_suspended", "recovery_required", "recovery_commands_pending"].every(key => typeof value[key] === "boolean") ||
      value.monotonic_valid !== (value.observed_at_us !== null) ||
      (value.monotonic_valid && BigInt(value.observed_at_us) < 0n) ||
      value.waiting_capacity !== 4 || value.durable_live_capacity !== 4 || !Array.isArray(value.waiting) ||
      value.waiting.length > 4 || value.waiting_count !== value.waiting.length || !integer(value.durable_live_count, 4) ||
      value.durable_live_count < value.waiting.length ||
      value.active === undefined || (value.active !== null && !object(value.active))) fail();
  const ids = new Set();
  const entry = (row, position) => {
    if (!object(row) || !decimal(row.id) || row.id === "0" || ids.has(row.id) || !decimal(row.zone_id) || row.zone_id === "0" ||
        !decimal(row.requested_ul) || row.requested_ul === "0" || !decimal(row.effective_revision, 4294967295n) ||
        !integer(row.pc_serial, 4294967295) || row.pc_serial === 0 || !integer(row.vc_serial, 4294967295) ||
        !integer(row.outlet, 3) || !integer(row.trigger, 5) || row.position !== position ||
        !(position ? row.phase === 0 : integer(row.phase, 9) && row.phase > 0 && row.phase !== 7) ||
        !["deadline_us", "not_before_us", "window_close_us", "civil_open_epoch_s", "civil_close_epoch_s", "remaining_at_observation_us"]
          .every(key => time(row[key])) ||
        ![null, true, false].includes(row.deadline_reached)) fail();
    ids.add(row.id);
    const qualified = value.monotonic_valid && row.deadline_us !== null && BigInt(row.deadline_us) >= 0n;
    if (qualified !== (typeof row.deadline_reached === "boolean") || qualified !== (row.remaining_at_observation_us !== null)) fail();
    if (qualified) {
      const observed = BigInt(value.observed_at_us), deadline = BigInt(row.deadline_us);
      if (row.deadline_reached !== (observed >= deadline) || BigInt(row.remaining_at_observation_us) !==
          (observed >= deadline ? 0n : deadline - observed)) fail();
    }
  };
  if (value.active) entry(value.active, 0);
  value.waiting.forEach((row, i) => entry(row, i + 1));
  if (value.durable_live_count < value.waiting.length + (value.active ? 1 : 0)) fail();
  return value;
}
