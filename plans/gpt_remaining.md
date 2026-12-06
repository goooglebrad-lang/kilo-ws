# Remaining Modernization Work

Updated: 2026-12-03. Requirements: `plans/gpt_plan.md`.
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
  qualify target startup/history clock consumers beyond the verified host clock
  callback and live validity/age/uncertainty projection. Qualify bounded I/O,
  rollover/recovery and physical clock/error limits; remove other unqualified
  uptime or fabricated-validity paths without freshening cached acquisitions.
- [ ] **GP-07:** Qualify target durable claims, recurrence-bound occurrence identity
  and clock/edit behavior beyond verified host cold-recovery, v1/v2 exclusions and
  compaction. Complete commissioned
  volume/flow/prime/coast feasibility and qualify full-loop latency on target.
  Multi-schedule extensions and target authority/RTC remain separate gates.
- [ ] **GP-08:** Journal policy/hold/soak state atomically with admission/results;
  integrate authoritative configuration edits, persisted campaign limits/rearm
  and recovery with the product owner. Qualify sensor channel/binding/calibration,
  physical warm-up/freshness and response diagnostics; add a separately enabled
  capped fallback only with commissioned limits. Qualify target checkpoint/cold
  re-enable and configuration/policy migration beyond the verified host-model slice.
- [ ] **GP-09:** Wire the typed owner into target startup and remaining non-zone
  domains; migrate legacy records and route every remaining writer through required
  CAS. Extend verified pure draft inspection and saved current-value/projection
  explanations to historical explicit/omitted/default/inherited presence (not
  recorded by schema 1). Finish full provenance resolution,
  restart-safe transactional topology apply, retired-ID policy and explicit rearm.
  Legacy RAM-backed writes and simulator shape refusal do not close those gaps.
- [ ] **GP-10:** Finish bounded manifest routing for remaining product/target storage;
  replace remaining non-zone RAM stores and the 3.4 MiB SD backing array, add an
  SD-aligned append journal, complete geometry/partition accounting and prove the
  remaining acknowledgement boundaries survive forced termination. Layout migration,
  rollback/authenticity and target media qualification remain incomplete.
- [ ] **GP-11:** Extend verified host-model clean-close/cold OPEN, disabled idle
  recovery and configuration-rebind transactions to remaining
  essential-state domains and qualified target recovery/re-enable; install a real independent authority loader and
  rollback/high-water protection. Integrate guards into other authorities and
  remaining state domains, asynchronous submission/completion, qualified transport
  recovery, and compaction compatibility for any future guard/state schemas.
- [ ] **GP-12:** Route every remaining draw class through the shared admission and
  settlement authority. Replace separate maintenance accounting; finish campaign caps,
  LEVEL calibration, refill history, uncertainty reconciliation, service views,
  crash/system coverage and target resource integration.

## Nodes And Bus

- [ ] **GP-13:** Complete HELLO/session/boot/capability pages beyond verified
  identified VC messages and live-runtime command results; finish duplicate caches, sequence exhaustion
  handling and qualified wire-budget limits.
- [ ] **GP-14:** Qualify target command ACK/NACK arbitration beyond verified
  portable/simulator correlation, VC fencing and PC cancellation/immutable-retry
  guards and the eight-entry volatile PC accepted-result history with scoped wire
  metadata; complete remaining node caches and reboot-persistent session authority.
  See `../docs/implementing.md` for verified software slices.
- [ ] **GP-15:** Implement STM32 RX ring/overrun recovery; verify TX-complete/DE
  behavior, finite-buffer and stuck-DE regressions, and actual target timings.
- [ ] **GP-16:** Qualify the integrated prioritized WC transaction/poll adapter
  against actual UART/DE and remote-idle/framing/session authority; cover target
  feedback-shim execution, safety saturation, negotiated leases and physical timing.
- [ ] **GP-17:** Implement provisioned bounded unicast, collision handling,
  durable address/session assignment and retirement/readback, validated re-arm
  and full-inventory qualification beyond CRC/role/address semantic guards.
- [ ] **GP-20:** Implement actual per-outlet/mask/PWM actuation, pressure control,
  overshoot handling, common-cause sensor quality, balancing and service policy.
- [ ] **GP-21:** Implement the complete typed scoped fault registry and dependency
  policy; audited clear/resume, full recovery-target projection and qualified
  physical isolation. Distinguish readable, suspended, isolated, fenced and
  unavailable states throughout the product.

## Runtime And Simulation

- [ ] **GP-18:** Bind actual target storage/configuration and remaining wet triggers;
  extend verified durable manual FIFO admission and proactive waiting expiry to
  remaining draw classes/target integration. Qualify the current pure live FIFO,
  original deadline/window-at-observation evidence and atomic authority-bound
  queued-only cancellation beyond the prior queue slice's verified Werror218/218,
  ASan/UBSan214/214, Node320/320 and Arm ELF4/4 software gates. Target media/timing,
  native-browser and physical qualification remain open; those counts are not
  current pressure/history-slice full-gate evidence. Finish wet recovery/reconciliation and
  audited resume beyond the verified host arbiter/budget/keyed STOP and idle-recovery path.
- [ ] **GP-19:** Finish remaining configuration domains, telemetry cache, scoped
  faults and asynchronous storage completion ownership beyond the verified WC bus
  adapter and wire-only simulator PC delivery feedback. Keep raw Hall/model-session
  observations explicitly separate; remove other unqualified feedback bypasses.
  Qualify the headless per-device command/feedback link mask beyond direct-core
  VC/PC-loss and SC074 no-restart regressions; local permit/lease stepping is not
  wire-timing or physical-closure evidence.
- [ ] **GP-22:** Build one coupled tank/meter/pump/manifold/outlet/VC/pipe/soil world
  with destination receipts and an independent conservation oracle. Qualify full
  hardware observability beyond the supported-host model-only VC pressure
  separation in both product snapshots/history and test-UI labels; retain supported
  PC pressure without treating model pressure as installed VC sensing.
- [ ] **GP-23:** Unify interactive and headless system runtime, event ordering and
  expiry precedence beyond verified monotonic interactive pacing independent of HTTP requests.
- [ ] **GP-24:** Complete typed effective faults, calibrated noise/distributions,
  streamed evidenced progress and full seed/trace bundles beyond the verified
  opt-in pinned catalog/isolated requested-job API/UI. Live-owner equivalence and
  independent plant oracles remain distinct from headless fixture assertions.
  Never interpret a model pass as physical acceptance or authority to re-enable.

## Product Services

- [ ] **GP-25:** Complete remaining portable service domains and target transport
  beyond verified owner CAS, keyed operations, scoped STOP/global ABORT, current
  clock, scoped owner Diagnostics, saved-policy preview, clean-run browser decisions
  and consistent control/event/shared-ledger projections. Full eligibility, wet audited recovery and lifecycle
  history remain separate from readable snapshots or admission acknowledgements.
- [ ] **GP-26:** Qualify target HTTP/task ingress beyond verified bounded,
  nonblocking host client I/O/deadlines/backpressure; bound synchronous handlers/media,
  complete session-token/authentication/TLS and target trust policy beyond verified
  host allowlisting, actual-port/origin guards and explicit launcher/LAN opt-in.
  Qualify sequenced SSE backlog/invalidation and remaining slow-client behavior.
- [ ] **GP-27:** Implement typed versioned history records and production writers,
  full-journal/time-series projections and retention budgets beyond the verified
  bounded recent-owner query/browser view, atomic CSV/JSON snapshot export and
  typed retained-ID lookup with truthful storage-error/absence separation.
  Recent/retained/browser-export evidence now preserves strict recorded rejection,
  isolation quality and effective revision; electrical evidence is not hydraulic
  isolation, mechanical closure or current safety permission. Do not infer per-plant receipts.
- [ ] **GP-28:** Extend verified identity/content-generation recent-operation pages/
  atomic export and strict-range hot-only scalar usage with coverage evidence to
  complete typed snapshot/eviction reporting, hot/SD merging and uncertainty/
  coverage reconciliation. The separate schema-1 qualified scalar JSON export
  scans full physical capacity across recovered holes, selects SD else hot without
  merging, and reports invalid flags, excluded unknown time, null units and source
  counter guards. `scan_complete` is not byte-pinned media or complete history;
  `complete:false` remains mandatory and truncated transport is not success.
  Shipped legacy CSV/JSON remains unchanged. Current slot/scalar coverage stays
  incomplete. The three-feature software slice passed Werror219/219,
  ASan/UBSan215/215 (RTOS excluded), Node324/324 and clean Arm ELF4/4;
  firmware totals/hash are unchanged. Remaining full-scope qualification stays open.
  The new schema-1 `/history/pages` contract adds stateless full-physical-slot
  logical-content SHA-256 pins, paired snapshot/cursor, selected-source coverage
  and pre-output verification. Its two O(capacity) scans per page do not qualify
  low-latency target I/O, byte-media authentication, hot/SD merging or full history.
   This link-loss/paging/diagnostic-lookup slice passed Werror219/219,
   ASan/UBSan215/215 (RTOS excluded), Node335/335 and clean Arm ELF4/4;
   firmware hash/totals are unchanged. Full-scope qualification remains open.
- [ ] **GP-29:** Extend verified owner manual watering/readiness, existing-schema
  structured editing/preview and clean-run/read-only maintenance workflows to
  remaining screens and future approved schema domains; qualify native-browser offline/reconnect
  behavior and audited resume without discarding retained intent or auto-rearming.
  Qualify the current live FIFO view and exact-row queued-cancel review, freshness/
  visibility fences and ambiguous-outcome blocking; no browser countdown, automatic
  mutation replay or active STOP fallback is implied by queue observation.
  Versioned in-flight ambiguity now survives transport failures/reload and later
  refusals; qualified same-key readback can recover a lost operation ID. This is
  not cross-tab locking or permission to clear unknown outcomes without evidence.
  Persistent keyed retry, selected STOP/global ABORT and readiness freshness are
  verified software slices, not browser-layout or complete eligibility evidence.
  Keep revoked/wet-interrupted recovery distinct from disabled idle recovery and
  qualified clean-open. Software owner-health/freshness, resnapshot/read-generation
  fences and independent telemetry-quality guards are verified; complete ordered
  event replay, physical source-age and browser-layout qualification remain open.
  Qualify explicit Diagnostics retained-ID lookup beyond the shared strict History
  validator/renderer and GET authority/record/authority software regressions.
  Typed absence is not failed-read unknown; lookup grants no readiness, recovery
  or actuation permission and never runs automatically on load/reconnect.
- [ ] **GP-30:** Implement exclusive bounded refill/reconcile/prime/blow-out jobs,
  confirmation/cancellation/progress, authoritative check results/deadlines and
  durable incomplete-job recovery. The verified owner maintenance view is
  read-only shared-ledger evidence, not wet-job implementation or LEVEL sensing.
- [ ] **GP-31:** Implement the real PSU codec/runtime and measured I/O, reserve
  policy, stop/isolate/flush/shutdown acknowledgement and external-PC evidence.
- [ ] **GP-32:** Implement real per-role image capacity/loader, exclusive update
  ownership, resumable/cancellable updates, boot/version confirmation and trust policy.
- [ ] **GP-33:** Integrate PC-only clock/config/budget/journal/scheduler/executor/
  history and diagnostics, run guards and fenced authority handover.

## Qualification And Release

- [ ] **GP-34:** Bind real sensor/actuator/media/RTC/HTTP/PSU ports, owner mailboxes
  and completions; obtain physical bring-up, stack, latency and isolation evidence.
- [ ] **GP-35:** Execute repaired isolated real-server Playwright startup and authored
  watering regressions with browser dependencies; repair remaining seeded-value oracles;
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
