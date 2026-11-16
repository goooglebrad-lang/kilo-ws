# Comparison and Project Gap Answers

Access date: **2026-11-14**. This document contains unapproved recommendations, not new implementation claims. See [profiles](verified-analogues.md), [source URLs](sources.md) and [research method](research-brief.md). `Unknown` means not established in inspected sources, not unsupported by the product.

## Comparison Matrix

| Dimension | OpenSprinkler 2.2.1(7) | ESPHome sprinkler | SIP core | Fixed project implication |
| --- | --- | --- | --- | --- |
| Control principle | Stored programs, stations, master demand [OS-1/2] | Embedded switch-coordination state machine [ESP-1/2] | Local Python timing thread and web application [SIP-1/3] | WC generates/adjudicates requests; PC enforces bounded local actuation; explicit standalone authority |
| Calendar | Weekly/monthly/interval/single-run; fixed/repeated starts [OS-2] | Surrounding local or external automation [ESP-1] | Weekday/odd/even/interval and recurrence windows [SIP-2/3] | Persist occurrence identity; invalid time blocks civil schedules, not STOP |
| Moisture | Binary wet inhibit; separate analog adjustment facilities documented [OS-1/2] | Threshold-to-queue automation example [ESP-1] | Core inspected proves rain input; moisture strategy unknown | Freshness, filtering, hysteresis, cooldown and dose caps remain project design |
| Cycle/soak | Per-zone max cycle/min soak; balanced cycles; retained cooldown on stop [OS-1] | Divider reduces duration and increases repetitions; guaranteed minimum soak not established [ESP-1/2] | Recurrence/interstation delays, per-zone soak guarantee unknown [SIP-2/3] | Explicit eligibility timestamp, subdose budget and parent operation; not just repeat count |
| Concurrency | Sequential groups plus parallel/bundles [OS-1] | Multiple controllers/shared pump demand; optional valve overlap [ESP-1/2] | Sequential or concurrent [SIP-2/3] | One shared-domain delivery at a time; never simultaneous redundant pumps |
| Manual arbitration | Queue or run-now/pause same group [OS-1] | Separate single/full/queue modes; queue precedes auto-advance [ESP-1] | Run-once bump/preemption choices [SIP-2] | Explicit queue or reject, not silent replacement; safety has priority in all modes |
| Stop | Stop All clears queue; Pause auto-resumes; disable-auto permits manual [OS-1] | Shutdown follows delays; pause saves runtime state [ESP-1/2] | Stop zeros outputs and clears schedule [SIP-2] | Preserve STOP(target) vs latched ABORT_ALL; no reboot auto-resume |
| Offline watering | Explicit schedule operation without Internet [OS-2] | Local execution possible; automation placement and timeout policies matter [ESP-1/4/5] | Local scheduling path, no cloud call in reviewed core [SIP-2/3] | No WiFi/browser/cloud requirement for watering/protection |
| Offline browser | Local/AP access documented; full cold-cache asset behavior not independently verified [OS-1/2] | Default external JS; local assets configurable [ESP-6] | Local browser server; full asset audit not performed [SIP-1/3] | Bundle all required UI assets and test empty-cache offline access |
| Flow measurement | One combined meter; overlap attribution warning; 90s station settling [OS-1] | Sprinkler-core flow policy unknown | Inspected-core flow policy unknown | Meter total is not proof of water at a particular plant; use short-dose pulse confidence |
| Leak/flow shutoff | End-run high-flow notification verified; immediate leak shutoff not verified [OS-1] | Unknown in reviewed sprinkler core | Unknown in reviewed core | Safety detection/stop/latch contract must be explicitly designed/tested |
| Other protection | Model-specific overcurrent shutdown; binary rain/soil inhibition [OS-1] | Timing coordination and startup off; hydraulic diagnosis not established [ESP-1/2] | Rain stop and output-off restart path [SIP-2/3] | Do not confuse voltage/current command evidence with mechanical closure |
| Commissioning | AP setup, local address, station attributes, diagnostics [OS-1] | YAML/config-generation plus logical entities [ESP-1/3] | Local options and station/master table [SIP-5] | Discover identity, map real topology, calibrate, explicitly authorize wet tests, then arm |
| History | Controller logging and diagnostics documented [OS-1/2] | Persistent numbers do not establish complete operation history [ESP-1] | Program/station/runtime log, bounded by count [SIP-2] | Requested/measured/estimated/uncertain volume and config revision in each record |
| Update | Internet catalog or manual local upload; compatibility/reset warnings [OS-3] | Network OTA plus recovery safe mode; platform-specific guarantees [ESP-7/8] | git/plugin update followed by restart [SIP-1/4] | Role-bound image manifests, safe exclusive admission, realistic staging and readback |
| Direct deployment | Different controller hardware | Framework integration not evaluated for fixed targets | Linux Python, not MCU firmware | Borrow behavior, do not replace fixed hardware/toolchain |

## Explicit Project Gap Answers

### A1. Should Zones or Pumps Run in Parallel?

**Answer: no for shared-meter deliveries**, consistent with SYS-T-002. OpenSprinkler explicitly acknowledges that overlap makes station flow attribution unreliable [OS-1]. ESPHome shared-pump demand only prevents premature switch-off; it does not serialize distinct deliveries [ESP-2]. The two project pumps are redundant alternatives, not independent resources. A trunk output plus its selected VC is one path, not permission to serve multiple destinations simultaneously.

**INFERENCE:** Keep one arbiter covering schedules, moisture, manual, diagnostics, commissioning and updates. A soak may release delivery ownership only after safe stop/isolation; another destination may use the meter afterward. Scope a suspected trunk isolation failure to the shared affected path under SYS-T-006. Do not add flow meters to solve attribution.

### A2. What Does Cycle/Soak Need Beyond Repetition?

**Answer:** an explicit per-destination minimum non-watering interval and cancelable subdoses. OpenSprinkler provides a verified precedent; ESPHome divider alone does not guarantee a gap [OS-1, ESP-1]. Parent operation identity, cumulative volume/time budget and cooldown survive command-mode changes. Preserve cooldown when canceling remaining subdoses; SYS-T-005 already requires safe recovery rather than automatic continuation after reboot.

**Unresolved:** actual cycle durations, soak durations, maximum subdose volume and moisture response delays must come from plant/hydraulic calibration and simulation, not lawn-controller defaults. Even-dose balancing is a candidate, not a requirement to ignore pulse quantization or hard volume caps.

### A3. How Should Moisture and Calendar Requests Interact?

**Answer:** separate request generation from admission and delivery, as ESPHome's threshold-to-queue example illustrates [ESP-1]. **INFERENCE:** Coalesce repeated dry observations for the same pending destination, recheck valid/fresh moisture before admission, apply hysteresis/cooldown, and serialize with calendar/manual requests. A late queued moisture request may no longer be needed. A schedule and moisture event must not silently produce two unrestricted doses.

**Unresolved:** OR versus AND semantics, urgency priority, expiry, fairness, sensor-failure fallback and daily budgets require an explicit product decision. None of the reviewed sources supplies a universally appropriate plant policy. Propose deterministic FIFO among equally eligible requests, expiry and per-zone coalescing, subject to SYS-T-002 fairness; do not copy unconditional queue precedence.

### A4. Is a Local Web Server Sufficient for Offline-First Operation?

**Answer: no.** ESPHome defaults demonstrate external browser assets and independent network/API timeout policies [ESP-4/5/6]. OpenSprinkler explicitly separates offline schedules from optional Internet services [OS-2]. SYS-F-002 must be verified with the browser closed, WiFi absent and Internet absent as separate conditions.

**INFERENCE:** Serve scripts, styling, fonts/icons needed for controls locally from the WC; report last sync/time quality; do not transfer OpenSprinkler's RTC assumptions to the Pico 2 W. No Internet-dependent photos, weather, account or notification service belongs in the essential watering path. Passwordless UI remains local/trusted-network only; origin validation, non-GET mutations, request identity and maintenance admission are appropriate defenses without introducing a mandatory password or pretending they authenticate arbitrary LAN clients.

### A5. Does a Flow Alert Prove Leak Safety?

**Answer: no.** OpenSprinkler's documented high-flow alert occurs after a run, and its electrical overcurrent shutdown is a different protection [OS-1]. No inspected analogue establishes the project's full leak-response or redundant-pump contract.

**INFERENCE:** Define startup grace, expected pulse/flow bands, zero-flow timeout, maximum time/volume, post-stop flow check and fault latch using existing PC observations. Stop on unsafe or uncertain common-path behavior and report uncertainty; acknowledgement must not clear a present fault (SYS-T-007). Do not blindly switch to the backup pump after every low-flow event: empty supply, blockage or leak may affect both. Source evidence supports making the distinction, not a specific failover algorithm. Exact thresholds, detection latencies and failover prerequisites remain hardware-qualified decisions.

### A6. Can Per-Plant Volume and Valve Closure Be Reported as Measured?

**Answer:** only the common-meter volume is directly measured by the stated meter. Destination delivery is estimated from the selected path and hydraulic assumptions; pyramid branch equality is an assumption requiring commissioning. Neither a successful command nor switched voltage proves a mechanically closed VC or water arriving at its pot (SYS-T-006/010).

**INFERENCE:** Display requested volume, measured common volume, estimated destination volume, residual/uncertain volume and evidence quality separately. No extra VC pressure, flow, current or position sensor is proposed. For very short doses, evaluate pulse quantization; do not copy a 90-second settled-average policy that would discard most useful dosing evidence [OS-1].

### A7. What Commissioning and UI Patterns Are Transferable?

**Answer:** local entry, named zone mapping, bounded manual tests, explicit run/queue/soak/inhibit states, diagnostics and config backup [OS-1, ESP-1, SIP-5]. Physical discovery and logical mappings are different from proof of plumbing correctness. The source system requires editable topology/mappings and authorized hydraulic testing; analogue research does not move those features into simulator-only UI.

**INFERENCE:** Guide the operator through identity/role discovery, real four-output/VC mapping, calibration status, dry diagnostics, explicitly authorized wet test, evidence review and arm confirmation. Show why watering is inhibited. Keep STOP distinct from Pause and from disable-automatic; never implement one ambiguous toggle with all three meanings. Hide raw pump/valve switches even in maintenance; commands still pass through bounded safety ownership [ESP-1].

### A8. Which Update and Recovery Guarantees Can Be Borrowed?

**Answer:** backup/migration warnings, hardware-compatible image selection, update state visibility and a recovery mode are evidenced patterns [OS-3, ESP-7/8, SIP-4]. No analogue proves multi-controller atomic update or rollback on STM32G030/PC/VC resources.

**INFERENCE:** Retain SYS-T-012: update under exclusive maintenance authority with outputs safe, known power, role/hardware/protocol binding, integrity, measured staging size and post-boot running-version readback. An upload success or ACTIVE protocol state is not proof of activation. A Linux git pull is not a suitable MCU update design. Whether resume, rollback, dual image or service reflash is possible must be answered per target from its actual memory map; do not add hardware or claim recovery that does not fit.

## Candidate Verification Cases

These are additions/inputs to the required scenario suite, not executed tests or a replacement for its minimum 50 cases. IDs are research-local, not system requirement IDs. Each scenario should record revision, seed, topology, stimulus, expected state transition, maximum response bound and evidence artifacts.

| Research case | Stimulus | Expected project observation | Existing anchor |
| --- | --- | --- | --- |
| AR-V01 | Simultaneous schedule, dry-VC, manual and wet-test requests | One shared delivery, bounded deterministic queue/rejections, no dual pumps | SYS-T-002/003 |
| AR-V02 | STOP during watering or soak; immediate new request | Remaining subdoses canceled; no wrong-target stop; retained configured cooldown | SYS-F-001; SYS-T-005 |
| AR-V03 | ABORT_ALL then a schedule due and a reconnecting stale browser START | Outputs safe, queue empty, suspension latched, old request cannot reopen path | SYS-F-001; SYS-T-003 |
| AR-V04 | Only one destination enabled with divider/subdoses | Explicit minimum soak still holds without another zone filling the gap | SYS-T-005 |
| AR-V05 | Repeated noisy dry samples, stale sensor and wet transition while queued | No queue flood; freshness/hysteresis policy and pre-admission recheck visible | SYS-T-002/007/008 |
| AR-V06 | Internet off, WiFi off and API/browser absent in separate runs for more than 15 minutes | No network-driven reset of local irrigation/protection; outage and clock quality visible | SYS-F-002 |
| AR-V07 | Empty browser cache with Internet blocked | Local UI loads all essential assets, shows live truth and can issue bounded STOP | SYS-F-002 |
| AR-V08 | High flow, no pulses, stuck pulses and post-stop pulses | Distinct bounded responses; record evidence/uncertainty, no false component certainty | SYS-T-006/007/010 |
| AR-V09 | Common-path fault followed by backup-pump request | No blind failover into same fault; configured eligibility and latch enforced | SYS-T-002/006/007 |
| AR-V10 | Reset or civil-clock jump during delivery/soak | Outputs off after reset, no automatic residual dose, no replay or extended safety permit | SYS-T-004/005 |
| AR-V11 | Queue capacity exhausted or moisture traffic continuous | Explicit full/expiry status and fair service, never silent overwrite or starvation | SYS-T-002/013 |
| AR-V12 | Config/import/mapping edit while active | Reject/stage atomically; no altered live dose or silent re-arm | SYS-F-005; SYS-T-008 |
| AR-V13 | Wrong-role image, interrupted upload, repeated update and reboot | Clear refusal/recovery status, safe outputs, running-version readback, no fabricated rollback | SYS-T-012 |
| AR-V14 | Tiny dose below one flow pulse and incomplete hydraulic test | Quantized/uncertain delivery visible; test remains incomplete, never fabricated PASS | SYS-F-003; SYS-T-010 |

## Residual Research Limits

The comparison does not establish commercial Hydrawise/Rachio/Gardena fault policies, formal safety ratings, exact wet-test thresholds, RS-485 fault timing, project resource fit, plant-specific calibration, security certification or physical anti-siphon isolation. Those remain separate engineering/qualification work. Documentation research can justify a pattern and its test, but cannot mark project requirements implemented or hardware safe.
