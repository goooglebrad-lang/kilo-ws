# Legacy reference index

Lookup targets for the legacy identifiers that still appear in
[STATUS.md](STATUS.md) and the requirement blocks. These IDs come from
the retired consolidated requirement source and the modernization plan;
they are not new-tree requirement IDs.

- `GS-xx` acceptance scenarios — recovered from the retired
  `requirements/gpt_requirements.md` (git `97fa059^`).
- `GP-xx` modernization tasks — headings in [../plans/gpt_plan.md](../plans/gpt_plan.md).

## Acceptance scenarios (GS)

| ID | Scenario | Verifies (new IDs) |
| --- | --- | --- |
| <a id="gs-01"></a>GS-01 | Blank/corrupt role and valid WC/standalone programs at boot; only explicitly enabled owner waters. | SYS-T-001, SYS-F-002 |
| <a id="gs-02"></a>GS-02 | WC and diagnostic master contend during AUTO; one owner, read-only diagnostics, no duplicate delivery. | SYS-T-001, SYS-T-002 |
| <a id="gs-03"></a>GS-03 | 1 PC + 32 VCs including slow/duplicate nodes; complete or explicit rejected inventory, never 32-node truncation. | COM-T-001, COM-T-003, COM-T-004 |
| <a id="gs-04"></a>GS-04 | Replace VC, reconnect old serial, reboot after assignment; old binding retired, new device unarmed until approved. | COM-T-002, SYS-T-008 |
| <a id="gs-05"></a>GS-05 | Two consecutive automatic doses without test-only reset; both have distinct accepted operations and actual meter increments. | SYS-T-003, PC-T-001, SYS-T-010 |
| <a id="gs-06"></a>GS-06 | Duplicate START during flow, replay after stop, double-click HTTP; one baseline/operation and no extra water. | SYS-T-003, COM-T-003 |
| <a id="gs-07"></a>GS-07 | STOP wrong target, STOP queued target, ABORT_ALL in every phase; correct scope, verified stopping, queue semantics. | SYS-T-002, SYS-F-001, UI-F-002 |
| <a id="gs-08"></a>GS-08 | OPEN/close/status loss, wrong-node/stale ACK, delayed renewal, different device boot times; bounded local safe response. | COM-T-003, COM-T-004, SYS-T-006 |
| <a id="gs-09"></a>GS-09 | Four-plant Pyramid versus single/group Trunk VC; correct target calculation and no claimed measured equal split. | WC-F-001, PC-T-001, SYS-T-010 |
| <a id="gs-10"></a>GS-10 | Two soil zones wet/dry; swap/change only one sample; decisions remain independent. | WC-F-002, WC-T-001 |
| <a id="gs-11"></a>GS-11 | Moisture window opens while dry; exactly one campaign trigger, not schedule plus moisture double-dose. | WC-F-002, WC-T-003 |
| <a id="gs-12"></a>GS-12 | Schedule/manual/moisture compete near cap; reserve atomically and never silently bypass rolling cap. | SYS-T-002, WC-T-003 |
| <a id="gs-13"></a>GS-13 | Midnight during soak, backward time, reboot with unknown downtime; no shortened soak or replenished budget. | WC-T-002, WC-T-003, SYS-T-004, SYS-T-005 |
| <a id="gs-14"></a>GS-14 | Stuck-dry/wet, disconnected, reverse-calibrated, noisy and slow soil sensor; bounded campaign and honest quality. | WC-T-001, WC-T-002, SYS-T-007 |
| <a id="gs-15"></a>GS-15 | Daily/weekly/N-day/multiple-start/monthly, February/leap day and overnight windows; preview equals execution. | WC-F-003, SYS-T-004 |
| <a id="gs-16"></a>GS-16 | Invalid RTC, WiFi loss, fixed-offset change, DST repeated/nonexistent time if supported; no replay/extended permit. | SYS-T-004, SYS-F-002 |
| <a id="gs-17"></a>GS-17 | Repeated scheduler tick at same epoch and ten-year time jump; missed counts idempotent and work bounded. | WC-F-003, SYS-T-013 |
| <a id="gs-18"></a>GS-18 | Edit volume/schedule/mapping during active window and active dose; no lost owner, replay or auto-arm. | COM-T-002, SYS-T-005, SYS-T-008 |
| <a id="gs-19"></a>GS-19 | Crash at every operation/claim/reservation/commit boundary; uncertain recovery, no automatic remaining-dose replay. | SYS-T-005, SYS-T-009 |
| <a id="gs-20"></a>GS-20 | Suspension expires, season crosses year, weather stale/offline and indoor zone; no catch-up, correct optional fallback. | WC-F-004, WC-F-005 |
| <a id="gs-21"></a>GS-21 | Empty/near-empty tank, wrong geometry, invalid LEVEL and partial refill; ledger/UI/world reconcile, no fictitious capacity. | WC-T-003, WC-T-004 |
| <a id="gs-22"></a>GS-22 | Pulse quantization, bouncing/missing pulses, prime/coast and dose below resolution; reject or report bounded uncertainty. | PC-T-001, SYS-T-010 |
| <a id="gs-23"></a>GS-23 | Common-manifold leak, blocked outlet, detached tube, air and deadhead; correct evidence/scope, no unjustified reserve attempt. | PC-T-001, SYS-T-006, PC-T-002, PC-T-003, SYS-T-007 |
| <a id="gs-24"></a>GS-24 | Stuck-open VC plus next VC on same Trunk, siphon after electrical OFF; inhibit shared scope, require manual isolation if necessary. | SYS-F-001, SYS-T-006, SYS-T-007 |
| <a id="gs-25"></a>GS-25 | Both pressure channels move together, one drifts, ADC reference fails; distinguish hydraulic change from invalid measurement. | PC-T-002, SYS-T-007 |
| <a id="gs-26"></a>GS-26 | Healthy alternating pump cycles, one confirmed failure, both fail, reboot counters; bounded switch and lifetime preservation. | PC-T-003, SYS-T-009 |
| <a id="gs-27"></a>GS-27 | CCU heartbeat loss and repeated restart; assert rail outputs throughout grace/expiry/recovery, not only state enum. | WC-T-005 |
| <a id="gs-28"></a>GS-28 | Mains/battery transfer, critical voltage/temp, unknown charging and external-PC power; safe scope-aware load shedding. | WC-T-005, WC-T-006 |
| <a id="gs-29"></a>GS-29 | Prime/blow-out without acknowledgement, during watering, with air pulses and interrupted operation; actual bounded actuator sequence. | SYS-T-002, PC-F-001 |
| <a id="gs-30"></a>GS-30 | Maximum self-test with unsupported sensor, wrong check ID, insufficient tank and cancellation; honest terminal results. | SYS-T-007, SYS-F-003 |
| <a id="gs-31"></a>GS-31 | Shutdown with active dose, residual flow or blocked storage; not-ready until evidence, emergency stop never blocked. | SYS-F-004, SYS-T-009 |
| <a id="gs-32"></a>GS-32 | Two clients write stale config; blank/negative/overflowed IDs and timings; no aliasing or partial live change. | SYS-T-008, UI-T-002 |
| <a id="gs-33"></a>GS-33 | Normal start/stop scripts and forced termination after acknowledged config change; documented persistence semantics hold. | SYS-T-009 |
| <a id="gs-34"></a>GS-34 | Two real zone deliveries, partial failure and replacement; journal/usage/export agree on identity, quality and volume. | SYS-T-010, UI-T-001 |
| <a id="gs-35"></a>GS-35 | Full 100-day maximum-series history, damaged wrapped ring, SD missing, pagination under append/eviction; exact records or explicit gaps. | SYS-T-011, UI-T-001 |
| <a id="gs-36"></a>GS-36 | Mixed telemetry/events/watering plus unknown sensor; no cross-unit aggregate and no fabricated zero gaps. | SYS-T-011, UI-T-001 |
| <a id="gs-37"></a>GS-37 | Representative-size update, wrong role, cancel/reload, power loss at each stage and second update; no actuation/unrecoverable success claim. | SYS-T-002, SYS-T-012 |
| <a id="gs-38"></a>GS-38 | Desktop/mobile/keyboard, all nine sections/assets, both supported languages; configure effective weekly/monthly/group plans. | UI-F-001, UI-F-003 |
| <a id="gs-39"></a>GS-39 | Server lost after successful snapshot, stale stream, reconnect; visible freshness and exact operation reconciliation. | UI-F-002 |
| <a id="gs-40"></a>GS-40 | Cross-origin command, oversized/slow HTTP, update/export traffic and notification outage during dose; control unaffected. | COM-T-004, SYS-F-002, UI-T-002, SIM-T-001 |
| <a id="gs-41"></a>GS-41 | Backup/import/reset/network-only reset; no auto-arm or silent lifetime-counter erasure. | COM-T-002, SYS-F-005 |
| <a id="gs-42"></a>GS-42 | Physical dose changes tank, pipes, plant/soil and pulse sensor consistently; deliberately inconsistent meter catches residual. | SIM-T-002 |
| <a id="gs-43"></a>GS-43 | Same scenario x1/x2/x10, interactive/headless, heavy HTTP, pause/reset and different timesteps; equal simulated-time outcome. | SIM-T-003 |
| <a id="gs-44"></a>GS-44 | Scoped mechanical/signal/bus/media/power faults and selective reboot; effects occur at boundary, unsupported faults rejected. | FLT-T-001 |
| <a id="gs-45"></a>GS-45 | Disable critical behavior in a test mutation; acceptance fails. Exercise default, standalone and 32-VC-plus-PC fixtures. | SIM-T-004 |
| <a id="gs-46"></a>GS-46 | Complete operational target image, stack high water, IRQ/UART load, watchdog/tick wrap; resource gates enforced in CI and hardware qualification. | SYS-T-014 |

## Modernization tasks (GP)

| ID | Task | Plan line |
| --- | --- | --- |
| <a id="gp-01"></a>GP-01 | Freeze Requirements, Capability Profile and Commissioning Gates | [gpt_plan.md:264](../plans/gpt_plan.md#L264) |
| <a id="gp-02"></a>GP-02 | Convert Audit Probes into Permanent Regression Tests | [gpt_plan.md:277](../plans/gpt_plan.md#L277) |
| <a id="gp-03"></a>GP-03 | Define Portable Identity, Operation and Measurement Contracts | [gpt_plan.md:290](../plans/gpt_plan.md#L290) |
| <a id="gp-04"></a>GP-04 | Repair Immediate State-Machine Safety Defects | [gpt_plan.md:303](../plans/gpt_plan.md#L303) |
| <a id="gp-05"></a>GP-05 | Fix Bounded Parsing, Static Serving and Immediate UI Defects | [gpt_plan.md:317](../plans/gpt_plan.md#L317) |
| <a id="gp-06"></a>GP-06 | Implement Clock Authority and Monotonic Recovery | [gpt_plan.md:330](../plans/gpt_plan.md#L330) |
| <a id="gp-07"></a>GP-07 | Make Recurrence Incremental, Explicit and Previewable | [gpt_plan.md:344](../plans/gpt_plan.md#L344) |
| <a id="gp-08"></a>GP-08 | Refactor Moisture Policy and Soak State | [gpt_plan.md:358](../plans/gpt_plan.md#L358) |
| <a id="gp-09"></a>GP-09 | Extract Stable Effective Configuration and Safe Apply | [gpt_plan.md:372](../plans/gpt_plan.md#L372) |
| <a id="gp-10"></a>GP-10 | Add Durable Media Ports and Paged Storage | [gpt_plan.md:386](../plans/gpt_plan.md#L386) |
| <a id="gp-11"></a>GP-11 | Implement Operation Journal, ID Allocation and Recovery | [gpt_plan.md:400](../plans/gpt_plan.md#L400) |
| <a id="gp-12"></a>GP-12 | Unify Tank Ledger and Rolling Water Budgets | [gpt_plan.md:415](../plans/gpt_plan.md#L415) |
| <a id="gp-13"></a>GP-13 | Define and Implement Protocol v2 | [gpt_plan.md:429](../plans/gpt_plan.md#L429) |
| <a id="gp-14"></a>GP-14 | Implement PC/VC Operation Fencing and Observable Command Results | [gpt_plan.md:443](../plans/gpt_plan.md#L443) |
| <a id="gp-15"></a>GP-15 | Repair UART RX and Transmit Completion | [gpt_plan.md:457](../plans/gpt_plan.md#L457) |
| <a id="gp-16"></a>GP-16 | Add Shared Bus Transactions, Polling and Supervision | [gpt_plan.md:470](../plans/gpt_plan.md#L470) |
| <a id="gp-17"></a>GP-17 | Implement Commissioning, Discovery and Replacement Workflow | [gpt_plan.md:484](../plans/gpt_plan.md#L484) |
| <a id="gp-18"></a>GP-18 | Implement the Single Arbiter and Delivery Executor | [gpt_plan.md:497](../plans/gpt_plan.md#L497) |
| <a id="gp-19"></a>GP-19 | Make CcuRuntime the Shared Application Owner | [gpt_plan.md:512](../plans/gpt_plan.md#L512) |
| <a id="gp-20"></a>GP-20 | Complete PC Hydraulic Outputs, Sensor Protection and Pump Policy | [gpt_plan.md:526](../plans/gpt_plan.md#L526) |
| <a id="gp-21"></a>GP-21 | Implement Scoped Fault, Readiness and Recovery Policies | [gpt_plan.md:540](../plans/gpt_plan.md#L540) |
| <a id="gp-22"></a>GP-22 | Connect One Hydraulic and Soil World | [gpt_plan.md:553](../plans/gpt_plan.md#L553) |
| <a id="gp-23"></a>GP-23 | Unify Simulation Runtime and Deterministic Pacing | [gpt_plan.md:567](../plans/gpt_plan.md#L567) |
| <a id="gp-24"></a>GP-24 | Implement Boundary Faults and Real Scenario Execution | [gpt_plan.md:580](../plans/gpt_plan.md#L580) |
| <a id="gp-25"></a>GP-25 | Extract Portable Product Service and Revision-Aware API | [gpt_plan.md:593](../plans/gpt_plan.md#L593) |
| <a id="gp-26"></a>GP-26 | Decouple HTTP I/O, Stream Assets and Enforce Local Security | [gpt_plan.md:610](../plans/gpt_plan.md#L610) |
| <a id="gp-27"></a>GP-27 | Implement Typed Production History and Retention Budget | [gpt_plan.md:623](../plans/gpt_plan.md#L623) |
| <a id="gp-28"></a>GP-28 | Implement Correct Query, Usage and Streaming Export | [gpt_plan.md:637](../plans/gpt_plan.md#L637) |
| <a id="gp-29"></a>GP-29 | Implement Zone-Centric Live Product UI | [gpt_plan.md:650](../plans/gpt_plan.md#L650) |
| <a id="gp-30"></a>GP-30 | Implement Real Maintenance and Check-Run Workflows | [gpt_plan.md:665](../plans/gpt_plan.md#L665) |
| <a id="gp-31"></a>GP-31 | Complete PSU Link, Power Policy and Safe Shutdown | [gpt_plan.md:678](../plans/gpt_plan.md#L678) |
| <a id="gp-32"></a>GP-32 | Implement Feasible Per-Role Update and Recovery | [gpt_plan.md:692](../plans/gpt_plan.md#L692) |
| <a id="gp-33"></a>GP-33 | Implement PC-Only Runtime and Authority Handover | [gpt_plan.md:706](../plans/gpt_plan.md#L706) |
| <a id="gp-34"></a>GP-34 | Bind Complete Target Services to Existing Hardware | [gpt_plan.md:722](../plans/gpt_plan.md#L722) |
| <a id="gp-35"></a>GP-35 | Complete Browser and Concurrency Acceptance | [gpt_plan.md:737](../plans/gpt_plan.md#L737) |
| <a id="gp-36"></a>GP-36 | Rewrite Acceptance Scenarios and Add Fault/Crash Matrix | [gpt_plan.md:750](../plans/gpt_plan.md#L750) |
| <a id="gp-37"></a>GP-37 | Enforce CI, Resource and Reproducibility Gates | [gpt_plan.md:764](../plans/gpt_plan.md#L764) |
| <a id="gp-38"></a>GP-38 | Migrate, Qualify Hardware and Reconcile Handover | [gpt_plan.md:777](../plans/gpt_plan.md#L777) |
| <a id="gp-39"></a>GP-39 | Add Optional Seasonal, Localization, Notifications and Backup Features | [gpt_plan.md:791](../plans/gpt_plan.md#L791) |
| <a id="gp-40"></a>GP-40 | Add Optional Weather/Temperature Advisory Policy | [gpt_plan.md:804](../plans/gpt_plan.md#L804) |
