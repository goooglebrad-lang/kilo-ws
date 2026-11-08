# Remaining Modernization Work

Updated: 2026-11-06. Requirements: `plans/gpt_plan.md`.
Only open implementation, integration and qualification items are listed here.
Completed work and verification evidence belong in `docs/implementing.md`.
Each GP item maps to a requirement ID via `requirements/TRACEABILITY.md`.

## Safety And Contracts

- [ ] **GP-01:** Validate CP units, ranges and ownership against real hardware;
  enforce capability profiles and their cross-constraints in validators.
- [ ] **GP-02:** Complete probe-to-regression mapping, exact multi-page tests,
  two on-wire doses without reset, session/source/operation rejection and mutation evidence.
- [ ] **GP-03:** Complete request/result/snapshot/storage-completion contracts;
  integrate them into the shared owner/service and finish capability-aware
  validation and per-target sizing.
- [ ] **GP-04:** Qualify stop/valve timing and feedback correlation on hardware;
  complete all fault-path and TEST-mode safety regressions and scoped recovery policy.
- [ ] **GP-05:** Complete strict numeric and credential-preservation coverage;
  execute immediate UI boundary browser regressions, verify service integration
  and qualify concurrent dist-asset publication and socket rejection responses.

## Control And Storage

- [ ] **GP-06:** Bind real RTC/NTP/reset sources and qualified persistent regions;
  integrate the clock/checkpoint ports into product host and target startup and
  service/history publication. Qualify bounded I/O, rollover/recovery and physical
  clock/error limits; remove remaining host-model uptime/fabricated-validity paths.
- [ ] **GP-07:** Persist production claims/watermarks and stable occurrence IDs;
  bind shared recurrence preview to product services/UI; complete commissioned
  volume/flow/prime/coast feasibility and qualify full-loop latency on target.
  Durable claims require authoritative stable schedule IDs and edit semantics.
- [ ] **GP-08:** Journal policy/hold/soak state atomically with admission/results;
  integrate authoritative configuration edits, persisted campaign limits/rearm
  and recovery with the product owner. Qualify sensor channel/binding/calibration,
  physical warm-up/freshness and response diagnostics; add a separately enabled
  capped fallback only with commissioned limits. Portable restrictions and
  simulator edit suspension are not durable product-state recovery.
- [ ] **GP-09:** Wire the typed config owner and qualified validation/quiesce
  callbacks into product host/target startup; migrate legacy records and route
  every writer through required CAS. Finish field-presence/provenance resolution,
  restart-safe transactional topology apply, retired-ID policy and explicit rearm.
  Legacy RAM-backed writes and simulator shape refusal do not close those gaps.
- [ ] **GP-10:** Route product storage through bounded paged/manifest backends and
  a documented state directory (`--ephemeral`/`--persist`); replace the RAM-backed
  host config stores and the 3.4 MiB SD backing array, add an SD-aligned append
  journal, complete product geometry/partition accounting and wire `start.sh`/
  `stop.sh` SIGKILL escalation. The portable manifest/region view is verified but
  unused by live owners and offers no layout migration, rollback or authenticity.
- [ ] **GP-11:** Implement complete essential-state checkpoints, clean-close and
  audited recovery/re-enable; install a real independent authority loader and
  rollback/high-water protection. Integrate guards into other authorities, durable
  claims/ledger settlement, full-journal recovery-target projection, asynchronous
  submission/completion, qualified transport recovery and latch-aware compaction.
- [ ] **GP-12:** Make the shared ledger the actual admission/settlement authority;
  atomically journal reservations/results with admissions and account for every
  draw class. Replace separate maintenance accounting; finish campaign caps,
  LEVEL calibration, refill history, uncertainty reconciliation, service views,
  crash/system coverage and target resource integration.

## Nodes And Bus

- [ ] **GP-13:** Implement HELLO/session/boot/capability pages, observable command
  results, identified VC messages, complete duplicate caches, sequence exhaustion
  handling and qualified wire-budget limits.
- [ ] **GP-14:** Emit command ACK/NACK; enforce end-to-end freshness/session
  correlation, VC fencing, node-boundary duplicate-result caching and
  reboot-persistent session authority.
- [ ] **GP-15:** Implement STM32 RX ring/overrun recovery; verify TX-complete/DE
  behavior, finite-buffer and stuck-DE regressions, and actual target timings.
- [ ] **GP-16:** Integrate prioritized shared transactions and target polling;
  qualify remote-idle/framing/session authority, safety queue saturation,
  negotiated leases, freshness and send-error propagation.
- [ ] **GP-17:** Implement provisioned bounded unicast, collision handling,
  durable address/session assignment and retirement/readback, validated re-arm
  and full-inventory qualification.
- [ ] **GP-20:** Implement actual per-outlet/mask/PWM actuation, pressure control,
  overshoot handling, common-cause sensor quality, balancing and service policy.
- [ ] **GP-21:** Implement the complete typed scoped fault registry and dependency
  policy; audited clear/resume, full recovery-target projection and qualified
  physical isolation. Distinguish readable, suspended, isolated, fenced and
  unavailable states throughout the product.

## Runtime And Simulation

- [ ] **GP-18:** Bind actual target storage and effective configuration; route all
  triggers through one arbiter with real budget barriers, complete revalidation,
  FIFO/expiry, recovery/reconciliation and audited resume. Expose operation-scoped
  stop through the product service rather than direct mutation paths.
- [ ] **GP-19:** Finish one shared application owner for effective config, telemetry
  cache, arbiter, faults, bus and storage completions. Replace the separate host
  WateringRuntime, fingerprint reconstruction and direct simulator feedback.
- [ ] **GP-22:** Build one coupled tank/meter/pump/manifold/outlet/VC/pipe/soil world
  with destination receipts and an independent conservation oracle.
- [ ] **GP-23:** Unify interactive and headless system runtime, event ordering and
  expiry precedence; make wall-clock pacing independent of HTTP requests.
- [ ] **GP-24:** Add typed effective fault injection and execute requested YAML
  scenarios with progress/cancellation instead of the hardcoded API scenario.

## Product Services

- [ ] **GP-25:** Implement the portable service over CcuRuntime, v2 revision and
  idempotency APIs, operation lifecycle/stop endpoints and typed errors.
- [ ] **GP-26:** Move bounded client I/O off the owner loop; add timeouts,
  backpressure, trusted Host/rebinding and session-token policy, explicit
  development/LAN opt-in, sequenced SSE backlog/invalidation and slow-client tests.
- [ ] **GP-27:** Implement typed versioned history records and production writers,
  journal projections, per-series retention budgets and attributed two-zone history.
- [ ] **GP-28:** Add snapshot/generation/high-water cursors, eviction reporting,
  hot/SD merging, range-correct usage and uncertainty/coverage reconciliation.
- [ ] **GP-29:** Connect the UI to the service lifecycle; add persistent idempotency,
  operation STOP/ABORT_ALL/resume, effective-policy editing/preview and explicit
  stale/offline deadlines.
- [ ] **GP-30:** Implement exclusive bounded refill/reconcile/prime/blow-out jobs,
  confirmation/cancellation/progress, authoritative check results/deadlines and
  durable incomplete-job recovery.
- [ ] **GP-31:** Implement the real PSU codec/runtime and measured I/O, reserve
  policy, stop/isolate/flush/shutdown acknowledgement and external-PC evidence.
- [ ] **GP-32:** Implement real per-role image capacity/loader, exclusive update
  ownership, resumable/cancellable updates, boot/version confirmation and trust policy.
- [ ] **GP-33:** Integrate PC-only clock/config/budget/journal/scheduler/executor/
  history and diagnostics, run guards and fenced authority handover.

## Qualification And Release

- [ ] **GP-34:** Bind real sensor/actuator/media/RTC/HTTP/PSU ports, owner mailboxes
  and completions; obtain physical bring-up, stack, latency and isolation evidence.
- [ ] **GP-35:** Repair Playwright server startup and seeded-value oracles;
  complete nine-section, mobile, keyboard, conflict/retry/reconnect, origin and
  slow-client acceptance against the real service.
- [ ] **GP-36:** Complete GS mapping, shared-runtime system scenarios, independent
  physical/meter/ledger oracles, crash/property/mutation coverage and its gate.
- [ ] **GP-37:** Add required separate host, sanitizer, browser, cross-build and
  resource CI jobs; pin reproducibility and publish maps/budgets and bounded-work regressions.
- [ ] **GP-38:** Implement crash-safe non-destructive migration tooling/fixtures,
  mixed-version qualification, physical measurements/procedures and the
  requirement-to-evidence release matrix.

## Optional Downstream Work

- [ ] **GP-39:** Implement seasonal policy, persisted locale, notifications and
  validated backup/import after core service stability.
- [ ] **GP-40:** Implement scoped fresh weather advice, provider fixtures and
  conservative fallback without direct actuation or bypassing core limits.
