# VC — Functional Requirements (VC-F-xxx)

Scope: user-visible valve-controller behavior — valve fault diagnostics.

### VC-F-001 — Valve diagnostics (SENSOR/COIL/STUCK)  [priority: M · status: deprecated] {CHANGED:2026-11-14}

The VC shall diagnose valve faults as STUCK, COIL or SENSOR by comparing commanded and sensed position with supply and soil measurements, report ambiguous faults as ambiguous, and never fabricate a PASS for unsupported checks.

Historical wording retained for traceability only. The fixed hardware does not
establish sensed mechanical position; VC-F-004 supersedes this diagnosis contract.
The legacy `test_vc` reference is component evidence, not physical detectability.

- **Origin:** S11
- **Added:** 2026-11-07 · **Changed:** 2026-11-14
- **Trace:** S11 · D07
- **Verify:** test_vc
- **Task:** —
- **Evidence:** —
- **Deprecated by:** VC-F-004

## Source Expansion (2026-11-14)

Legacy VC-F-001's component test reference does not establish mechanical position
feedback on the fixed board. VC-F-004 and VC-T-005 specify the physical evidence
boundary; the source conflict remains visible in [design-context.md](design-context.md).

### VC-F-002 — One valve for one commissioned plant group  [priority: M · status: planned] {NEW:2026-11-14}

The VC shall control its single existing water-valve drive for one commissioned plant or branched plant group and report immutable serial, current bus address, commanded drive, electrical evidence/quality, active operation and remaining lease. It shall not imply independently controllable plants within one VC group or attribute a measured volume to a plant without corresponding measurement. A command acknowledgement shall be distinguishable from confirmed electrical response and inferred hydraulic response.

- **Origin:** input_documents/vc.md §§1-2; evidence refinement
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** VC-T-001 · WC-F-001 · input_documents/system.md §2
- **Verify:** Planned one-plant/group fixtures; opening one VC cannot address a subgroup; commanded/electrical/unsupported-position states remain separate in status.
- **Task:** GP-14/GP-34
- **Evidence:** —
- **Deprecated by:** —

### VC-F-003 — Sensor and service status  [priority: M · status: planned] {NEW:2026-11-14}

The VC shall report soil-moisture raw/calibrated values, light, DS18B20 temperature, input supply and switched-valve voltage where existing channels are verified, each with units, age, quality and calibration identity. Missing/failed sensors shall not be reported as zero-valued healthy samples. Soil readings shall identify warm-up/settling and shall not be labelled volumetric water content absent appropriate calibration; no VC pressure measurement shall be advertised.

- **Origin:** input_documents/vc.md §§1-3
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** VC-T-006 · WC-T-001 · docs/capability-matrix.md
- **Verify:** Planned telemetry tests: unplug temperature, short/open soil input where detectable, stale ADC and uncalibrated light; report channel-specific unavailable/invalid states.
- **Task:** GP-14/GP-34
- **Evidence:** —
- **Deprecated by:** —

### VC-F-004 — Honest fault detectability and operator action  [priority: M · status: planned] {NEW:2026-11-14}

The VC shall distinguish supply warning/emergency, communications loss, sensor invalidity and commanded-versus-observed switched-voltage inconsistency. Source-requested coil short/open and mechanical stuck diagnoses shall be definitive only where a validated procedure on the existing circuit discriminates them; otherwise results shall state ambiguous electrical fault or unsupported check. Coil voltage shall never be represented as measured mechanical closure, and shared PC flow/pressure shall not localize a fault to a VC without a controlled diagnostic sequence.

- **Origin:** input_documents/vc.md §2; qualification of VC-F-001
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** VC-F-001 · VC-T-005 · D07 · design-context.md VC-C01
- **Verify:** Planned detectability matrix: disconnected coil, shorted coil, stuck-open/stuck-closed mechanism, failed divider and absent supply; indistinguishable observations must not yield different certain diagnoses.
- **Task:** GP-21/GP-34
- **Evidence:** —
- **Deprecated by:** —

### VC-F-005 — Local status indication  [priority: M · status: planned] {NEW:2026-11-14}

The VC shall use its existing LED for linked/normal soft blinking, communication loss rare sharp flashes, commanded valve-open normal frequent flashes, power absent off, startup lamp test and unusable fault regular flashes as specified in source §4. Fault and startup precedence shall be explicit. Valve-open indication shall mean commanded/electrically supported drive, not a mechanical position measurement. Ambiguous source flash-period wording shall be resolved before hardware acceptance.

- **Origin:** input_documents/vc.md §4; indication refinement
- **Added:** 2026-11-14 · **Changed:** —
- **Trace:** input_documents/vc.md:63-70 · design-context.md VC-C03
- **Verify:** Planned waveform tests: 200 ms flash every two seconds for link loss, two-second startup ramp, one-second on/off fault; frequent pattern and soft curve need approved timing/tolerance.
- **Task:** GP-34
- **Evidence:** —
- **Deprecated by:** —
