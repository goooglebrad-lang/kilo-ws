# System Fault and Readiness Matrix

This elaborates SYS-T-007 and SYS-T-020. It defines minimum required outcomes,
not a claim that each diagnosis is implementable or already implemented. A device
may only advertise a diagnosis supported by its actual sensors/circuit. Local
controller matrices refine detection and actuation without weakening this contract.

## Timing and Severity

Critical means a condition invalidates safe continued delivery; warning means
reduced capability without loss of the relevant protection; information means no
inhibit by itself. Severity is relative to the requested operation. A failed soil
sensor can inhibit a moisture target without blocking unrelated pyramid schedules.

For each detector, define `Tsample`, `Tfilter`, `Tdispatch`, `Tbus`, `Tactuate` and
`Tobserve` from the engineering register. The worst-case bound is the sum of the
applicable stages, including retries/contention and physical response. A local
trip shall not wait for a bus timeout. Critical stop shall not wait for storage,
Web access, user acknowledgement or completion of an export. These are symbolic
requirements until target measurements and hazard-specific limits are approved;
no arbitrary millisecond value is asserted as safe.

## Required Reactions

| Condition and available evidence | Severity/scope | Required immediate behavior | Latch and recovery | Operator explanation |
| --- | --- | --- | --- | --- |
| Invalid commissioned role/program or incompatible configuration | Critical for affected automatic operation | Keep dependent outputs off; diagnostics available | Validated revision and explicit arm | Identify missing role/configuration and required validation |
| Civil time invalid, RTC reset or holdover beyond accepted bound | Inhibit civil schedules | Block new scheduled starts; retain monotonic protections and STOP | Restore qualified time; apply selected missed-occurrence policy, never replay interrupted run | Clock source, quality, last sync and affected schedules |
| WiFi/browser/Internet unavailable | Warning for reachability only | Continue eligible local control/protection | Automatic link recovery; no irrigation re-arm caused solely by reconnect | Distinguish browser, WiFi and Internet status |
| Required node silent or stale command/session | Critical for dependent active path | Expire local actuation permits and stop affected delivery; do not assume remote output state | Reconcile identity/session/config/output evidence; explicit re-arm if critical latch | Last valid response, timeout and uncertain physical state |
| Duplicate address/identity or bus contention | Critical for affected authority | Reject ambiguous control; no broadcast actuation as repair | Commission unique identity/address and validate | Conflicting addresses/serials and safe commissioning instruction |
| PC enclosure WET or qualified severe leak condition | Critical shared hydraulic path | PC stops pumps/closes commanded outlets locally; WC inhibits shared affected deliveries | Fault absent plus required inspection/test and explicit clear/re-arm | Leak evidence versus inferred location; manual water isolation if needed |
| Pressure disagreement beyond qualified criterion | Critical when trustworthy pressure is required | Do not arbitrarily trust either sensor; stop or inhibit dependent operation | Qualified agreement/calibration and diagnostic review | Both values/quality; sensor identity of fault may be unknown |
| Overpressure, flow anomaly, no-progress or dose/time cap exceeded | Critical active path | Stop bounded delivery; retain consumed/uncertain water and cause | Investigate cause; no blind reserve-pump retry for common-path fault | Expected versus observed values, limits and isolation result |
| Post-stop pulses/pressure evidence consistent with continued flow | Critical shared affected path | Maintain safe commands and inhibit other users of path; request physical intervention | Verified isolation/recommissioning; acknowledgement alone insufficient | Outputs off does not prove flow stopped; possible siphon/leak rather than certain component label |
| Pump-specific qualified fault with healthy shared path | Warning/reduced redundancy or critical if no pump available | Bounded reserve attempt only under PC eligibility policy; never both pumps | Persist degraded pump state and service counters; repair/requalification | Which evidence permitted failover; available pump count |
| Soil sensor invalid/stale/out of diagnostic range | Inhibit bound moisture target | Do not water from stale or ambient humidity; apply only an explicitly commissioned fallback if chosen | Fresh valid reading and configured recovery/re-arm rules | Sensor age/quality, target impact, open preference if fallback unchosen |
| VC commanded voltage mismatch | Critical affected VC/path | End permit; command safe state; assess shared-path isolation | Electrical diagnostic resolution and hydraulic confidence as applicable | Voltage evidence, not mechanically sensed position |
| ADC reference/ground plausibility failure | Critical for protections using that ADC | Mark dependent measurements invalid and inhibit dependent actuation | Qualified reference/ground checks pass and fault-clear criteria met | Affected channels, not fabricated valid measurements |
| Rail overcurrent/undervoltage/battery temperature outside qualified limits | Critical affected power domain | PSU local protection independent of CCU; attempt safe handshake only when time/energy permits | Stable power and qualified conditions; explicit irrigation re-arm where latched | Which rail/protection tripped; lost-device state may be unknown |
| External power lost, battery available | Policy-dependent within qualified power envelope | Apply commissioned PREF-03; local hard power limits always override | Stable qualified supply and selected restart policy; interrupted runs never resume | Source and measured battery state, no unsupported charge percentage |
| Required configuration/admission persistence fails | Critical for new irreversible action | Reject affected new operation; stop safety action never waits for write | Valid durable state restored and reconciled | Accepted-in-memory versus durable state distinguished |
| Optional SD/history unavailable/full/corrupt | Warning unless required durable safety state depends on it | Continue only operations whose required persistence is intact; record/report coverage gap | Media recovery and honest new history interval | Missing duration/series, dropped records, no fabricated continuity |
| Update interrupted/incompatible/running-version unverified | Critical affected role's readiness | Outputs safe; no watering on unverified firmware/configuration | Actual supported recovery procedure and post-boot identity/version checks | Staged versus running version; service action if rollback unsupported |
| Display/key/buzzer failure | Warning or service limitation | Local protection remains active; expose fault through available channels | Restore peripheral; do not falsely confirm unobserved user input | Available alternative interface and unsupported local action |

## Fault Record Contract

Every occurrence records fault identifier, source identity, first/last observation,
quality, configured threshold/revision, current and worst severity, scope, active
or historical state, latch, operation linkage, recovery evidence and operator
acknowledgement. Use valid civil time when available plus monotonic time and boot
identity; an invalid clock cannot erase ordering or make the fault disappear.

Acknowledgement records awareness and may silence a buzzer. Clearing asserts the
documented recovery prerequisites. Re-arming permits new eligible work. These are
three different transitions, each visible through product and local interfaces.
Fault precedence shall keep the most safety-relevant condition visible while
retaining secondary faults; green ready status cannot hide critical/unknown state.

## Verification

Exercise SA-06, SA-10, SA-11 and SA-14 plus subsystem scenarios. Include failed
detection inputs, stuck-at values, stale-but-plausible data, bus loss during STOP,
power interruption during logging and concurrent faults. Record simulated
detection latency separately from measured target latency and physical isolation.
