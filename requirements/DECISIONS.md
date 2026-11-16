# Contradictions, Gaps and Decisions

Date: 2026-11-14. This register separates source-backed constraints, proposed
software resolutions, user preferences and engineering facts. **A proposal is not
user approval.** Existing frozen D01-D15 and commissioning CP-01-CP-20 in
`../docs/capability-matrix.md` remain referenced; new DEC identifiers do not replace
them. No option authorizes hardware changes.

## Source Conflicts

| ID | Conflicting or incomplete evidence | Resolution/proposal | Status and affected behavior |
| --- | --- | --- | --- |
| DEC-01 | PC pressure described as two I2C devices but pin table gives an ADC pressure input; LEVEL pin missing; WC/PSU timer/pin labels conflict (`input_documents/pc.md`, `wc.md`) | Confirm existing schematic/board mapping and electrical behavior; implement only confirmed channels; otherwise unsupported/unverified capability | Engineering gate, CP-01; do not rewire or add sensors |
| DEC-02 | PC always enters AUTO on power-up (`pc.md` section 4) versus WC-led default and safe authority selection | Retain standalone AUTO only for a valid commissioned standalone role/program; WC-owned PC remains non-actuating until valid authority handshake | Existing SYS-T-001/D01 direction; original wording conflict preserved |
| DEC-03 | Automatic discovery required; architecture claims collision resolution while system-design describes a simultaneous-HELLO race | Bounded provisioned unicast enumeration as existing modernization baseline; guided serial/address commissioning if unprovisioned; demonstrate duplicate-address rejection on real bus | Existing COM-T-001/GP-17; implementation/qualification open, not proof of plug-and-play |
| DEC-04 | System source requires product topology editing; webui2 section 4.5 places full editing in simulator | Product configures logical mappings of actual hardware; simulator alone creates virtual physical devices/world topology | Source reconciliation; SYS-F-007; do not remove user configuration functions |
| DEC-05 | UI source mentions VC pressure, two battery gauges, charge state; hardware does not establish these signals | Show only supported readings; absent values are unavailable, inferred values labelled estimates; no extra hardware or invented state | SYS-T-018; WC-T-006; UI capability qualification |
| DEC-06 | VC self-test demands coil short/open detection and old requirement refers to sensed position, but source exposes only voltage feedback | Advertise only diagnoses supported by confirmed circuit evidence; no position/flow/coil-current guarantee; mechanical isolation remains uncertain without hydraulic evidence | Engineering gate; VC requirements and SYS-T-006 |
| DEC-07 | WC display called OLED 320x240, code-like pin source specifies LCD 240x320 | Confirm installed controller/orientation; adapt layout in software to actual display; specify both logical layouts until verified | Engineering gate; no screen replacement |
| DEC-08 | Passwordless/plain HTTP source versus safe network control | Preserve no-password requirement, require trusted LAN, local assets and request-origin protections; disclose that hostile LAN control cannot be excluded | Source constraint, not an authentication claim; SYS-T-021 |
| DEC-09 | Maximum self-test called three stages but lists four domains | Four domains: power/electronics, sensors, communications, hydraulics; min/medium/max are test scopes, not domain count | Existing D02; SYS-F-003; no automatic boot hydraulics |
| DEC-10 | Trunk described as unlimited plants; production limit32 VCs; simulator describes up to30 per line/multiple PCs | Plant groups may exceed VC count subject to qualified delivery; production maximum32 VCs total and one PC; expanded simulation labelled stress-only | Source reconciliation; no expanded production hardware |
| DEC-11 | C/C++ allowed by original source; docs TODO requests PSU C11 while existing architecture/plan freeze PSU C++17 | Preserve existing C++17 CCU/PSU and C11 PC/VC/shared protocol baseline pending explicit architectural decision; do not infer migration from TODO | Documentary conflict; software choice, not source mandate to rewrite |
| DEC-12 | SYS-T-017 implemented wording claims all static/complete fit, while CCU SDK heap and placeholder services remain | Separate resource-gate primitive evidence from complete-product fit; require full linked service budgets and explicit bounded allocation policy | Evidence qualification; refine overbroad status without discarding component tests |
| DEC-13 | Source history >3 months; historical implementation's 100-day calculation covers one scalar series | Keep existing >=100-day target but calculate all actual series/rates/events/index/headroom; show coverage gaps and degraded storage | SYS-T-011; engineering capacity gate |
| DEC-14 | UI AUTO ambiguously denotes global watering enable versus PC standalone authority | Separate installation role, PC mode, automatic-watering enable and watering policy; display them independently | SYS-T-001; UI design; no implicit role change from enabling watering |
| DEC-15 | TEST may disable diagnosis; source asks direct output control | Permit only bounded maintenance authority; hard protection, ownership, stop and expiry remain active | Existing SYS-T-001/SYS-T-002; no unrestricted safety bypass |

## User Preference Decisions

The following conservative options are **proposals**, not newly approved policy.
Until chosen, requirements constrain safety and explicitly expose the unresolved
behavior. Existing mandated reboot-abort, hard limits and local autonomy are not
optional. A fallback cannot resume an interrupted operation or bypass sensor
requirements for a different unsafe action.

| ID | Question | Option A (recommended) | Option B | Guard regardless of choice |
| --- | --- | --- | --- | --- |
| PREF-01 | What should happen to a scheduled occurrence missed while off or while time was invalid? | Skip and record it; wait for next eligible occurrence | Offer one bounded, operator-approved make-up run after restored validity | Never automatic replay of an interrupted or already claimed occurrence; enforce dose/daily caps |
| PREF-02 | What happens when the bound soil sensor is invalid? | Suspend moisture-triggered watering for that target and alert | Allow an explicitly configured, bounded schedule fallback for that target | Never use stale/ambient humidity as soil truth; independent caps and fault visibility remain |
| PREF-03 | What is the desired behavior on battery power? | Stop safely and inhibit new watering; preserve monitoring and state while power permits | Continue qualified watering within measured battery/rail budget | PSU hard limits always win; unsupported battery capacity is not estimated as certain |

These choices affect policy, UI messages and acceptance tests, not hardware.
Engineering measurements (pins, sensor ranges, pump curves, battery limits,
actuator response) must not be answered by a preference vote.

The three preference questions were presented on 2026-11-14 and dismissed without
a selection. PREF-01..PREF-03 remain open; no option is recorded as approved. For
unattended deployment, the commissioned policy must be explicit. Documentation
and architecture work can continue with these decision boundaries visible.

## Analogue-Derived Rationale

Verified profiles, exact URLs and limitations are in `analogues/sources.md` and
`analogues/comparison-and-applicability.md`. These findings strengthen existing
contracts; they do not approve optional policies or prove hardware safety.

| Observation | Project treatment | Evidence |
| --- | --- | --- |
| OpenSprinkler documents unreliable per-station flow attribution during overlap | Retain shared-domain serialization and distinguish common-meter from estimated destination delivery | OS-1; SYS-T-002, SYS-T-010 |
| OpenSprinkler distinguishes Stop All, Pause and disabling automatic watering | Keep explicit STOP and latched ABORT_ALL; do not import auto-resume semantics | OS-1; SYS-F-001 |
| OpenSprinkler retains soak cooldown after STOP; ESPHome repetition does not itself establish minimum soak | Verify cooldown/subdose semantics across cancellation and mode changes; calibrate duration locally, not from lawn defaults | OS-1, ESP-1/2; WC policy; SYS-T-005 |
| ESPHome defaults include external browser scripts and independent WiFi/API reboot timeouts | Require cold-cache local-asset testing and separate WiFi/Internet/browser-loss tests; a local server alone is insufficient | ESP-4/5/6; SYS-F-002, SYS-T-021 |
| Flow notification is not demonstrated immediate hydraulic fault shutdown | Specify local detection/stop/latch behavior independently; do not infer reserve-pump safety from an analogue | OS-1; SYS-T-007; PC protection |
| SIP Linux/Python update workflow and ESPHome recovery depend on different platform resources | Reuse visible compatibility/recovery concepts only; size and verify each fixed target's update mechanism | SIP-4, ESP-7/8; SYS-T-012 |

## Previously Undefined Scenarios

| Scenario | Required resolution or proposed treatment | Trace |
| --- | --- | --- |
| Two browsers edit/start concurrently | Compare effective revision, single arbiter, idempotent operation identity, explicit conflict rather than last-write actuation | SYS-T-002, SYS-T-003, SYS-T-008 |
| Lost start reply then retry | Same operation outcome; unknown acceptance requires reconciliation, not blind fresh START | SYS-T-003; communication contract |
| Reboot mid-dose or during soak | Aborted/uncertain, no automatic remainder; retain consumed/reserved budgets and occurrence identity | SYS-T-005 |
| Missing optional SD/WiFi/display | Degrade history/reachability/presentation, not unrelated local safety; never invent missing history | SYS-F-002; SYS-T-011 |
| Common meter with multiple destinations | Serialize attributable deliveries; report group estimate, never exact per-plant measurement | SYS-T-002; SYS-T-010 |
| Post-stop water despite outputs off | Inhibit affected shared path; report isolation uncertainty and required physical intervention | SYS-T-006 |
| Pressure disagreement | Detect inconsistency, not automatically identify the faulty sensor; isolate if needed for safe regulation | PC-T-002 |
| Pump poor flow versus empty tank/leak/occlusion | Diagnose observable condition first; reserve pump only when eligible, bounded and not defeating a system fault | PC-T-003 |
| User records refill while run active | Serialize ledger change at authoritative owner; explicit timestamp/amount; no new physical refill mechanism | SYS-F-009 |
| Device replacement/address reuse | Bind by serial and current session/revision; retain old history; invalidate old permits and recommission | SYS-F-011; COM requirements |
| Sensor recovers or critical fault is acknowledged | Do not equate acknowledge, clear and arm; require recovery conditions and explicit re-arm where latched | SYS-F-008 |
| Incomplete calibration, unknown threshold or unmeasured latency | Mark affected capability unqualified and block only dependent action; show exact missing evidence | SYS-T-020 |
| Interrupted update with small single-bank MCU | Use only feasible existing storage/recovery; no unsupported rollback promise; safe maintenance state and honest recovery instructions | SYS-T-012 |
| Cold browser without Internet | Assets/help/control available locally; cached successful page is not offline acceptance evidence | SYS-T-021; UI requirements |

## Resolution Discipline

Detailed subsystem registers remain part of this register by reference:
`wc/design-context.md` (WC-C01..WC-C06 and WC-P01..WC-P02),
`pc/design-context.md` (PC-C01..PC-C05 and PC-P01..PC-P03),
`vc/design-context.md` (VC-C01..VC-C05 and VC-P01..VC-P02),
`comm/design-context.md` (C-01..C-05), `sim/design-context.md` (S-01..S-07),
`flash-sim/design-context.md` (M-01..M-04), and
`webui/screen-specification.md` (UI-D01..UI-D12). UI timing, field-length,
breakpoint, buzzer and local-key proposals are tentative design values, not measured
hardware facts or approved user preferences. In particular, UI-D06 offers Fn as an
immediate global ABORT_ALL shortcut versus retaining another Fn function and
designing an equally accessible stop mapping; no choice is authorized yet.

For each resolved decision record selected option, authority/date, affected IDs,
test changes and remaining qualification gates. Preserve rejected alternatives
where they explain source contradictions. Analogue-derived proposals require
citations to `analogues/` and an explicit difference/limitation statement.
