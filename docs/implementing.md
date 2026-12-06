# Implementing Log

Record progress here as work proceeds, distinguishing in-progress changes from
verified results. After verification, remove implemented substeps from
`plans/gpt_remaining.md`; keep only outstanding implementation, integration and
qualification there. Historical entries below describe the state at their date.
Each step below lists the requirement IDs it implements from `requirements/`
(see `requirements/README.md`).

## 2026-12-03 Verified Link Loss, Pinned Pages And Diagnostic Lookup

Exactly three bounded software features advance WC-T-007/VC-T-001/SIM-T-010,
FLS-T-007/UI-T-001 and UI-F-008/UI-F-021/SYS-T-010. Full requirement statuses,
hardware, persistent formats, limits and unapproved preferences remain unchanged.

1. The deterministic headless adapter now gates both WC command delivery and
   private-core feedback on each device's `wc.link` state. Local PC/VC steps still
   run, so loss cannot suppress local permit/lease expiry. SC074 requests 1,000,000
   uL, proves an active WC and running pump before loss at 1 s, reconnects at 14 s
   after the roughly 12.5-second VC lease, and finishes at 17 s with one delivered
   START/OPEN, no renewals, a stopped PC and de-energized VC. Unit cases separately
   prove unavailable feedback, reachable-PC stopping while the disconnected VC
   remains energized until its own expiry, PC-only loss/local permit expiry, no
   reconnect restart and reset of link/counter evidence on runtime reinitialization.
   Command counts describe harness delivery, not physical actuation. The existing
   coordinator often avoids emitting commands to known-down links; zero dropped
   commands is not evidence that the transport failed to model loss.
2. `GET /api/v1/history/pages` adds strict, bounded scalar-history pages without
   changing legacy logs/export. Source/channel/optional half-open UTC range bind
   a stateless SHA-256 pin over ring metadata, all physical-slot read outcomes and
   decoded record content. Paired snapshot/cursor continuations reject changed
   source/filter/content with 409 and out-of-set cursors with 400. Same-counter
   reloads with different content cannot silently continue. A second verification
   scan precedes all output; rows are copied before response writes. Pages preserve
   validity/raw flags, unknown-time policy and gaps/evictions. `page_complete`
   describes only the retained matching set; historical `coverage.complete` is
   always false. Identical logical projections may reuse a pin across restarts;
   this is not boot identity, byte-media authentication or merged history.
3. Diagnostics adds deliberate exact-ID retained lookup through authority/record/
   authority GETs, sharing History's strict validation and recorded-evidence
   renderer. Typed 404 absence differs from storage/transport/malformed unknown.
   Superseded IDs, changed authority, refresh, visibility and disposal invalidate
   late results. Rejection, revision, outcome and isolation remain recorded facts,
   not current readiness/permission or electrical-to-physical closure. No mutation,
   automatic reconnect/reload lookup or new operation admission is introduced.

| Executed gate | Result |
| --- | --- |
| Werror native rebuild and full CTest | 219/219: 87 unit, 26 integration, 102 scenario, four RTOS |
| ASan/UBSan rebuild and full CTest, RTOS excluded | 215/215; leak detection and halt-on-error enabled |
| Registered Node suites in both full matrices | 335/335: 154 watering, 30 queue, 54 history, 27 control, 33 diagnostics, 20 live status, 12 scenario, five network; zero skipped |
| Clean Arm build and ELF/resource verification | 4/4; input hash and all image totals unchanged |

JUnit: `/tmp/kilo/paging-final-host.xml` and
`/tmp/kilo/paging-final-sanitize.xml`. Native regressions cover strict paging
queries, exact multi-page filtered sets, source/filter/content conflicts, same
counter reloads, append/eviction, recovered CRC holes, signed-int64 boundaries,
32-row wrapped pages and output-time mutation isolation. SC073/SC074 and all other
registered scenarios pass. All 87 focused Diagnostics/History Node tests also pass
in independent review; no actionable defects were found in the scoped static
review of all three features. A prior test incorrectly expected an unsensed VC
cycle counter to prove an OPEN; it now verifies delivered OPEN commands instead.

Input hash remains
`b057c6fa1305c8a1426e8f07b591fab15f6da27a0efc313db6a978770ef930b5`.
PC flash/RAM 16156/3788 B, VC 14256/3428 B, PSU 10108/2828 B,
CCU 345100/315644 B. VC flash headroom is **80 B**. Paging stages a 12288-byte
response and two bounded 32-entry scans, and performs two O(capacity) traversals;
this host-only endpoint is not attached to the target HTTP stack or qualified for
low-latency target media/stack use. Headless link gates do not implement UART loss,
timing or physical isolation. Native-browser/mobile/offline, full shared-wire
fidelity, archive reconciliation and target qualification remain open.

## 2026-12-03 Verified Pressure And History Evidence

Exactly three bounded software features advance SIM-F-010/SIM-T-012,
FLS-T-007/UI-T-001 and SYS-T-010/UI-F-021. Full requirement statuses remain
unchanged; these are not full product or physical-qualification closures.

1. Both product VC topology projections report pressure unavailable, clear its
   validity and unsupported pressure-sensor fault, and exclude model VC pressure
   from product scalar sensor history. Supported PC pressure and VC moisture remain
   available. Nonzero hydraulic model pressure and injected model faults remain in
   the workbench, explicitly labelled model-only. The VC wire payload remains
   moisture-only; no pressure sensor or hardware capability was added.
2. `GET /api/v1/history/export/qualified` adds a separate schema-1 scalar JSON
   export, preserving shipped legacy CSV/JSON. Canonical optional signed-int64 UTC
   bounds are half-open. All physical slots are scanned, including surviving
   records after recovered holes. Coverage distinguishes readable/unreadable/empty,
   unknown-time exclusions, invalid samples, outside-range and returned counts,
   retained metadata, gaps and evictions. Values are legacy signed scalars with
   explicit validity and null universal unit, not owner-ledger or per-zone receipts.
   SD-else-hot selection is not merging. Counter changes invalidate scan completion;
   counters are not a byte-pinned media snapshot. `complete` is always false.
   Every transport-write failure stops output without successful chunk termination.
3. Recent operation rows, retained-ID details and CSV/JSON exports validate and
   preserve all 13 rejection classes, all four isolation classes and exact uint32
   effective-revision strings. Electrical evidence never becomes hydraulic or
   mechanical closure or a live safety guarantee. Missing/malformed owner fields
   are unavailable rather than defaulted; unknown volume remains distinct from zero.

| Executed gate | Result |
| --- | --- |
| Werror native rebuild and full CTest | 219/219: 87 unit, 26 integration, 102 scenario, four RTOS |
| ASan/UBSan rebuild and full CTest, RTOS excluded | 215/215; leak detection and halt-on-error enabled |
| Registered Node suites in both full matrices | 324/324: 154 watering, 30 queue, 53 history, 27 control, 23 diagnostics, 20 live status, 12 scenario, five network; zero skipped |
| Clean Arm build and ELF/resource verification | 4/4; input hash and all image totals unchanged |

JUnit reports: `/tmp/kilo/evidence-final-host.xml` and
`/tmp/kilo/evidence-final-sanitize.xml`. Regressions cover both product VC views,
model-only nonzero pressure/fault retention, supported sensor history, all 52
rejection/isolation combinations, malformed fields, exact revision bounds and
recent/retained/CSV/JSON parity. Qualified export tests dechunk and parse JSON;
cover strict/reversed/empty/signed ranges, unknown time, invalid samples, ring
wrap/evictions, a CRC hole with a later surviving slot, multi-chunk output,
reentrant source changes and every transport write boundary. Two old tests
expecting a valid synthetic VC pressure measurement were corrected to require
invalid/null product pressure instead. Independent review found no actionable
defects in this slice. Dedicated regressions do not exercise hot fallback or
pre-initialization unavailability; normal host startup attaches SD.

Target input hash remains
`b057c6fa1305c8a1426e8f07b591fab15f6da27a0efc313db6a978770ef930b5`:
this slice changes host/simulator/API/browser paths, not target-linked inputs.
PC flash/RAM 16156/3788 B, VC 14256/3428 B, PSU 10108/2828 B,
CCU 345100/315644 B. VC flash headroom remains **80 B**. Qualified scalar export
stages 4096-byte chunks and 256-byte rows, not a full export; it is not attached
to the target HTTP stack. Full merged history, physical sensors/isolation/timing,
target HTTP/media, stack peaks and native-browser/mobile qualification remain open.
No hardware, persistent formats, resource limits or PREF-01..03 were changed.

## 2026-12-02 Verified Live FIFO And Queued Cancellation

Exactly three bounded software features advance SYS-T-002, UI-F-018 and
FLS-T-014 under GP-18/25/29 without hardware, persistent-format or preference changes:

1. Pure live delivery snapshots project the coordinator's logical FIFO, with
   active work separate, up to four waiting slots and four durable-live slots
   total. Reading never expires, dispatches, reserves, flushes or rewrites history.
2. Original deadline/window bounds retain explicit live-run monotonic and original
   local-calendar domains. Remaining time is fixed at observation, not an ETA or
   countdown. Invalid/reset-domain observations suppress derived comparisons.
3. Authority-bound queued-only cancellation revalidates retained media, run/target
   evidence and ledger before one terminal commit/reservation release. Active,
   terminal, missing or promoted IDs refuse without generic STOP fallback.
   Ambiguous writes fence admission and retain the existing active safety-stop
   behavior. A committed cancellation does not confirm physical isolation.

The watering page mounts and disposes the queue card. All 18 English keys are
present. Streamed reads have a 6144-byte limit and three-second whole-body bound;
source/browser freshness, visibility, run identity and disposal invalidate unsafe
review state. Inline confirmation starts unchecked and never blocks emergency
controls. Lost/invalid replies disable further queued mutations while reads
continue, without automatic replay or new START/arm/resume.

Independent review found two UI issues, both fixed with regressions: owner-time
advances now restore freshness after long visibility/connection gaps without
renewing repeated observations, and observation-only remaining-time changes no
longer discard unchanged intent confirmation/acknowledgement. Identity, binding,
intent, position, authority and freshness changes still invalidate review.

| Executed gate | Result |
| --- | --- |
| Werror native rebuild and complete CTest | 218/218: 86 unit, 26 integration, 102 scenario, four RTOS |
| ASan/UBSan rebuild and complete CTest, RTOS excluded | 214/214; leak detection and halt-on-error enabled |
| Registered Node suites in both full matrices | 320/320: 154 watering, 30 queue, 49 history, 27 control, 23 diagnostics, 20 live status, 12 scenario, five network; zero skipped |
| Clean Arm cross-build and ELF/resource verification | 4/4; CCU flash +8 B, other totals and all limits unchanged |

JUnit: `/tmp/kilo/queue-final-host.xml` and
`/tmp/kilo/queue-final-sanitize.xml`. Real HTTP verifies FIFO order, original
deadlines, exact cancellation receipts, middle/tail removal, single reservation
release, stale authority, repeated cancellation and queued-to-active refusal while
the promoted delivery continues. The actual component is also loaded by the
HTTP-backed watering harness; DOM/platform freshness doubles do not qualify a
native browser or SSE integration. The initial HTTP fixture used an unsupported
budget key; it now uses the existing explicit synthetic flow/session qualification.

Firmware input hash:
`b057c6fa1305c8a1426e8f07b591fab15f6da27a0efc313db6a978770ef930b5`.
PC flash/RAM 16156/3788 B, VC 14256/3428 B, PSU 10108/2828 B,
CCU 345100/315644 B. VC flash headroom remains **80 B**. These are software/model
and static-fit results, not physical isolation, metering, target HTTP/media,
measured stack/timing, native-browser/mobile/offline or authenticated persistent
authority qualification. Full requirement statuses and PREF-01..03 are unchanged.

## 2026-12-01 Verified Policy Inspection And Retained Lookup

Exactly three new software features follow Manual FIFO And Replay Safety:
side-effect-free unsaved draft validation, saved effective-policy explanation,
and typed retained-operation ID lookup. SYS-T-008/010 and UI-F-007/011 advance
under GP-09/25/27 without hardware, schema-presence history or preference changes.

1. `/config/owner/validate` shares save normalization/semantic checks and returns
   revision-bound valid/field/reason/normalized candidate/effective dose, always
   permission:false and reservation:false. Inspection never calls preparation,
   writes/rebinds a journal, disarms devices, changes claims/campaign/soak or allocates
   IDs/water. Tests compare owner and media byte-for-byte, including active work and
   retained soak. A valid draft still cannot promise a later save or admission.
2. `/config/owner/explain` returns one revision-bound saved zone and the same
   projection-derived dose/plant basis as control, recurrence role and current
   stored/derived/inactive/unsupported classifications. Original explicit/omitted/
   default/inherited input was not recorded by schema 1 and is not invented.
   Separate explicit editor actions preserve drafts/CAS, bind validation to exact
   serialized input, and keep saved explanation distinct from unsaved edits.
   Full-response byte/deadline bounds and edit/selection/revision/route cancellation
   prevent stale, malformed or failed inspection from becoming validity/permission.
3. Typed `get_status` preserves full retained-journal results beyond eight RAM rows:
   verified absence is 404; storage/corruption/identity/unavailable evidence is 503.
   Boolean-only failure cannot claim absence. Authority advertises typed capability;
   GET metadata states read-only, no permission, incomplete coverage and monotonic
   times with unknowns intact. A separate History panel verifies pre/post identity,
   exact ID/metadata and stale input/disposal/visibility guards. Lookup never mixes
   rows into recent pages/exports or changes control intent. Twelve alternating
   keyed/unkeyed operations prove lookup beyond RAM retention and corruption after
   a found record is still reported with unchanged output. Validated reads may
   fence detected corruption, never repair it or fabricate zero delivery.

| Executed gate | Result |
| --- | --- |
| Reconfigured clean-first Werror host and complete CTest | 216/216: 86 unit, 24 integration, 102 scenario, four RTOS |
| Reconfigured clean-first ASan/UBSan and complete CTest, RTOS excluded | 212/212; leak detection and halt-on-error enabled |
| Registered Node suites in both full matrices | 289/289: 153 watering, 49 history, 27 control, 23 diagnostics, 20 live status, 12 scenario, five network; zero skipped |
| Typed lookup API focused executable | 24/24, including max-width response, legacy ambiguity, malformed ID/body and error separation |
| Reconfigured clean-first Arm and ELF/resource verification | 4/4; unchanged image totals and limits |
| Requirements index/custom traceability checker and whitespace gate | Passed; stable IDs and full statuses unchanged |

JUnit: `/tmp/kilo/policy-inspection-final-host.xml` and
`/tmp/kilo/policy-inspection-final-sanitize.xml`, zero failures/disabled/skipped.
Actual HTTP inspection during model pump activity preserves saved revision, budget
and running output while checking valid/invalid drafts, saved explanation and typed
read/absence. The initial test submitted a derived readback field; it now sends the
same writable shape as the editor (read-only moisture dose omitted). No acceptance
assertion was weakened. API authority-envelope tests retain exact identity checks
with the added typed capability. Only final passing matrices count as evidence.
Independent backend and frontend reviews found no confirmed material defects.
The frontend reviewer additionally ran five Node suites independently: 271 passed,
one opt-in live-server case skipped, zero failures. The full matrices above ran
that real-server case and all 289 Node cases without skips. No code change was
needed from either review. Final metadata and requirement checks are complete.

Target input hash is
`a7209c1a8824de67d283e6c6102c6e2fe638aebba2e186216541f2c9748aa2f6`.
Images remain PC 16,156/3,788 B, VC 14,256/3,428 B, PSU 10,108/2,828 B and
CCU 345,092/315,644 B flash/RAM; VC has 80 B flash headroom. New host/API/browser
services do not wire target HTTP/storage or qualify physical stack/timing/actuation.
Native-browser layout/mobile/interaction, full historical presence provenance,
typed archive browsing/retention, persistent authentication and physical gates
remain open. All three software features and their final evidence phase are complete.
No fourth feature, commit, push or new Agent Manager sessions were started.

## 2026-12-01 Verified Manual FIFO And Replay Safety

Exactly three new software features follow Scoped Diagnostics And History Evidence:
durable manual FIFO admission, prompt durable waiting expiry, and bounded volatile
PC accepted-command history. SYS-T-002, PC-T-005 and COM-T-008 advance under
GP-18/GP-14. Hardware, fixed limits and unapproved PREF-01..03 remain unchanged.

1. Fresh manual requests may join the existing automatic FIFO while other work
   remains active. All revision/binding/arm/boot/run/budget/policy and dispatch
   barriers remain. The waiting FIFO has four slots, but durable total-live capacity
   is four including active: normally one active plus three waiting. HTTP409
   `queue_full` allocates no new ID or debit and is distinct from media exhaustion.
   Retained-key lookup still precedes fresh-admission gates. Pure readiness reports
   both occupancies/capacities without suppressing global busy or claiming complete
   eligibility. The browser ignores only global busy with validated free capacity;
   other inhibitors and ambiguity/provenance guards remain. It retains one unresolved
   intent, offers explicit Queue request and shows deadline/window cancellation causes.
2. Every coordinator tick sweeps waiting work, even during an active delivery.
   Exact deadline/closed-window cancellation is committed before removal; shared
   reservations release once with zero charge, survivor FIFO order stays fixed,
   and active/dispatched work is not swept. Failure of write/sync/readback fences
   new work and invokes existing active stop/isolation. Committed EXPIRED/WINDOW
   survives replay; conservative campaign/policy debits are not refunded. Waiting
   consumes the original delivery deadline and never creates implicit resume.
3. Eight fixed PC cache entries retain accepted START/STOP/RENEW intent by command,
   operation, validated ingress source/session and renewal sequence as applicable.
   Exact retained intent returns historical DUPLICATE with no core mutation;
   changed intent conflicts, eviction falls back to existing core fences, and
   STOP_ALL always executes. Ordinary local/fault re-arm keeps history; boot init
   clears it. A metadata-aware node callback forwards valid frame identity in
   normal/protective dispatch while preserving old ACK correlation under TX fault.
   Target/simulator PC bindings register it; VC callbacks remain unchanged. Live
   PC_STATUS, not acceptance history, supplies running/dose/completion observations.

| Final executed gate | Result |
| --- | --- |
| Reconfigured clean-first Werror host build and complete CTest | 216/216: 86 unit, 24 integration, 102 scenario, four RTOS |
| Reconfigured clean-first ASan/UBSan and complete CTest, RTOS excluded | 212/212; leak detection and halt-on-error enabled |
| Node cases in both full matrices | 219/219: 97 watering, 27 control, 35 history, 23 diagnostics, 20 live status, 12 scenario, five network; zero skipped |
| Coordinator / PC-node / node-runtime focused cases | 84 / 37 / 22 pass; also included in full matrices |
| Reconfigured clean-first Arm and ELF/resource verification | 4/4; unchanged budgets; no target execution/timing claim |
| Requirements regeneration/check, custom checker and whitespace gate | Passed; IDs and full statuses unchanged |

JUnit evidence is `/tmp/kilo/manual-queue-final-host.xml` and
`/tmp/kilo/manual-queue-final-sanitize.xml`, both zero failures/disabled/skipped.
Actual HTTP tests cover concurrent-client admission/retry, cancellation without
interrupting the active pump, predispatch crash cancellation versus uncertain
active recovery, two sequential known deliveries and exact combined budget charge.
FIFO is checked using coherent owner phases: the next dispatch follows the first
durable terminal. Initial test assertions incorrectly expected actual-start times
in the operation response/history; unavailable times remain null, not invented.
Only final successful full runs count as verification. Independent read-only review
found no confirmed material defects, including acceptance-consumer/session checks.

Firmware input hash is
`5ba62697be85c7c2c61f9d7bb1f5f5efc9085417b2218848ca4253e20ea19c66`.
PC is 16,156 B flash / 3,788 B RAM; VC 14,256 / 3,428 B; PSU 10,108 /
2,828 B; CCU 345,092 / 315,644 B. PC cache/context adds 328 B RAM, no heap.
The shared metadata hook adds 64 B VC flash: only **80 B headroom remains**.
No limit was relaxed. See `resource-budgets.md` for checkpoint deltas.

All three software features and their final evidence phase are complete. Persistent
authenticated boot/session authority, hardware timing/stack/actuation qualification,
target storage/HTTP and remaining draw classes/typed queue UI remain explicit gates.
No fourth feature, commit, push or new Agent Manager session was started.

## 2026-12-01 Verified Scoped Diagnostics And History Evidence

Exactly three new software features selected after Restart Safety And Live Truth:
UI-F-008 scoped owner inspection; UI-F-011 bounded snapshot export; UI-F-011/
FLS-T-007 range-correct legacy usage with honest source/coverage. No hardware,
watering preference or automatic authority/recovery behavior changed.

1. Owner Diagnostics checks configured-zone page revisions and selected readiness
   scope, shows global/zone stable reason codes and health/observation metadata,
   distinguishes owner inhibitors from device-reported faults and missing evidence,
   and remains usable when optional legacy/history reads fail. Three-second full
   read deadlines, six-second read-age freshness, source-observation and generation
   fences plus route cleanup prevent stale/hidden evidence from becoming healthy.
   Review also exposed follow-up reads starting after the tab became hidden during
   acquisition. Read-entry and post-await visibility fences now suppress hidden
   detection/pagination/readiness continuation and publication; four regressions
   cover these boundaries and hidden initial loading.
   Inspection performs GET only, never arm/clear/recover/resume. This is browser
   read-age evidence, not proof of absolute physical source age or full fault lifecycle.
2. Owner export pins displayed authority/generation/high-water and validates all
   recent pages before offering a CSV/JSON download. The bound is eight operations,
   two pages, not full journal history. Schema carries incomplete coverage, counts,
   uL units, per-operation monotonic time and common-meter (not destination receipt)
   scope. Decimal strings/nulls remain exact; CSV consumers must import wide
   integers as text. Conflicts/failures/cancellation/refresh/disposal discard partial
   output, and prepared URLs are revoked on replacement/disposal. Independent
   review exposed a ledger-loading race when export invalidated its pending read;
   a fresh separate ledger read and regression close it without mixing ledger into
   export totals. Real-server watering coverage now also downloads and validates
   an actual owner snapshot with no mutation. Its small DOM double gained the
   standard `removeAttribute` API needed by the new cleanup path; assertions remain.
3. Usage honors canonical optional signed-int64 `[start,end)` UTC bounds and
   excludes unknown-time samples when ranged. No-range shipped inclusion of valid
   unknown-time/signed legacy scalars remains explicit. Source is hot-only even
   when SD export differs; no merge or per-zone/owner-ledger attribution is invented.
   Physical-slot scanning preserves survivors after recovered corrupt slots.
   Counts expose retention, evictions, gaps, unreadable/invalid and unknown-time
   evidence; completeness is always false, including empty ranges. Checked int64
   arithmetic refuses overflow; current 64-slot/int32 storage cannot reach it.
   Separate browser range controls validate exact safe integers and response scope,
   and cancellation/generation guards reject late/disposed results.

| Executed gate | Result |
| --- | --- |
| Clean-first Werror host build and complete CTest | 216/216: 86 unit, 24 integration, 102 scenario, four RTOS |
| Clean-first ASan/UBSan build and complete CTest, RTOS excluded | 212/212; leak detection and halt-on-error enabled |
| Registered Node suites in both final full matrices | 214/214: 92 watering, 27 control, 35 history, 23 diagnostics, 20 live status, 12 scenario, five network; zero skipped |
| Usage integration executable | 46/46 cases, also included in full CTest matrices |
| Reconfigured clean-first Arm and ELF resource summary | 4/4; unchanged budgets and all four image totals |

Final JUnit: `/tmp/kilo/diagnostics-history-final-host.xml` and
`/tmp/kilo/diagnostics-history-final-sanitize.xml`, zero failures/disabled/skipped.
The initial full run exposed the DOM-double omission above; only the final complete
reruns are counted. The verified firmware hash remains
`9b18a33881077a94b092f58073b62aa1ba1f9beebb9518f7ef65cfbb48f7bd9c`,
with PC 15,584/3,460 B, VC 14,192/3,428 B, PSU 10,028/2,828 B and CCU
344,644/315,644 B flash/RAM; VC has 144 B flash headroom. These host/browser/API
features do not wire target HTTP or qualify target media, source age or actuation.
Both confirmed independent-review findings are resolved and regression-tested;
no other material defects were reported. Final source has been rebuilt and both
complete matrices rerun after the hidden-tab fix. Requirements regeneration/check,
custom traceability validation and whitespace checks pass; full statuses stay unchanged.

Native-browser download/layout/mobile execution, complete typed full-journal
history and hot/SD merging, physical fault/session qualification and target HTTP/
media remain gates. All three software features and final evidence are complete.
No fourth feature, commit, push or new Agent Manager sessions.

## 2026-12-01 Verified Restart Safety And Live Truth

Implements the three features explicitly selected on 2026-11-30: crash-safe explicit
recovery, restart-safe scheduled occurrences, and trustworthy live status. Broader
hardware/unknown-water qualification is not inferred from these software changes.

1. Idle recovery adds a distinct durable RECOVER checkpoint, exact revision/token/
   operation-high-water requests, disabled/disarmed close state, immutable retry
   readback and compaction preservation. A separate fresh explicit OPEN is required;
   uncertain delivery, unknown inventory and revoked runs remain fenced. The typed
   API and deliberate browser choice expose capability separately from eligibility.
   Review exposed and closed configuration-edit binding and first-open baseline
   issues: exact old/new two-phase durable rebind precedes configuration append,
   fences admission until policy flush/resolution, and survives cold recovery and
   compaction. Both first-enable paths persist the complete policy baseline before
   the guard; only validated pristine policy prefixes retain bootstrap eligibility.
2. `ScheduledOccurrenceIdentity` names stable zone and local civil opening epoch.
   The admission barrier checks the current authoritative window before a durable
   claim and ADMIT. OP_POLICY v2 binds recurrence exactly, not dose/global revision;
   shipped v1 remains readable with conservative exclusion migration. Evaluated
   scheduled entries cannot be delete/re-added to reset claims. Scan writes occur
   on first evaluation and exclusion transitions, not every second. Focused loop
   verification passes 41 cases; full matrices also pass mixed-codec compaction,
   cold reconstruction, claim-only crash, edit and exclusion-preservation tests.
3. Full owner snapshots drive health: inhibited states warn, unavailable/incomplete
   eligibility is unknown. A six-second monotonic transport lease expires stalled
   streams; two-second one-shot resnapshotting never replays commands. Generation
   fences reject old callbacks, ABORT/transport loss/disposal invalidate pending
   reads, and leaving Control cancels its subscription. Telemetry receipt freshness
   and source quality are independent of SSE receipt. HTTP transport failure is
   sticky through headers/body/events/terminal chunks, without poisoning transport
   on invalid event arguments. Current scoped Node regressions pass 47/47.

Final verification is complete:

| Executed gate | Result |
| --- | --- |
| Complete Werror host build and CTest | 215/215: 86 unit, 23 integration, 102 scenario, four RTOS |
| Complete ASan/UBSan build and CTest, RTOS excluded | 211/211; leak detection and halt-on-error enabled |
| Node suites in both full matrices | 171/171: 92 watering, 27 control/maintenance, 15 history, 12 scenario, five network, 20 live status; zero skipped |
| Reconfigured clean-first Arm and ELF resource verification | 4/4; unchanged budgets; not target execution tests |
| Requirements index/custom checker and whitespace gate | Passed; no full requirement status promoted |

Machine-readable evidence: `/tmp/kilo/restart-live-final-host.xml` and
`/tmp/kilo/restart-live-final-sanitize.xml`, both zero failures/disabled/skipped.
Recovery fault-injection loops cover 115 bootstrap write-cut/sync/readback prefixes
and 141 rebind phase failures. Actual HTTP covers idle edit, SIGKILL, disabled
recovery, immutable retry, offline compaction/restart, explicit OPEN, then pump-running
SIGKILL and wet-recovery refusal. The compaction integration fixture now waits for
durable dispatch intent before its crash instead of assuming duplicate policy
records imply dispatch. Final independent source review found no confirmed material
defects in the completed rebind/baseline/recovery fixes.

Firmware input hash is
`9b18a33881077a94b092f58073b62aa1ba1f9beebb9518f7ef65cfbb48f7bd9c`.
PC remains 15,584 B flash / 3,460 B RAM; VC 14,192 / 3,428 B; PSU 10,028 /
2,828 B; CCU is 344,644 / 315,644 B. VC retains 144 B flash headroom. No
resource limit was relaxed. Policy payload grows from 80 to 98 B, within the
unchanged 128 B journal payload bound. Torn/corrupt tails deliberately remain fenced.

Native browser/layout execution, physical RTC/media/actuation qualification,
wet uncertainty reconciliation, authenticated fleet sessions and rollback resistance
remain separate gates. All three software features and their final verification/
evidence phase are complete. No fourth feature batch, new Agent Manager sessions,
commit or push.

## 2026-11-30 Verified Target Time And Evidence Safety

Selected on 2026-11-23 and completed with final verification on 2026-11-30:
exactly three high-priority software features after Configuration Safety, not the
separately researched HTTP/SSE/UI reliability work. Focused Werror checks pass6/6;
the final complete matrices and reconfigured clean Arm gates now pass below.

1. `shared/control/time.{h,c}` now extends unsigned modular 32-bit millisecond
   deltas into saturating microseconds. PC/VC task adapters use one zero-initialized
   state per task, with compile-time tick-width/rate guards. Tests cover two wraps,
   saturation, independent sources, exact PC permit/deadline and VC lease expiry,
   protective stop/close, PC priming and VC opening timeout across rollover.
   Sampling must occur at least once per full 32-bit period. No multi-wrap stall,
   task-liveness, reboot-continuity or actual FreeRTOS/oscillator qualification is
   inferred from portable tests and target compilation. Advances SYS-T-016/GP-14/16.
2. PC core/wire refuse zero and unknown-sentinel dose targets without mutation,
   including when minimum-pulse protection is zero. Saturated dose conversion and
   pulse-accumulator precision loss invalidate metering, suppress trustworthy
   completion and stop active work through the sensor-fault path. Overflow remains
   sticky across reset; an exactly representable relative dose remains valid when
   only lifetime *volume* saturates. Direct, wire, active/latched, phase and finite
   boundary tests preserve normal replay/dosing behavior. Advances PC-T-004/011.
3. Record validation adds role/address semantics to unchanged magic/CRC/16-byte
   layout; invalid stores do not erase existing backing. Role-bound loading is
   tested and used by PC/VC mains. SET_ADDRESS 0/255 cannot mutate/rebind/apply;
   1/254 remain supported. Builder arguments are parsed before narrowing/image
   access, with strict roles, numbers, duplicates, bounds and offset alignment.
   New `test_node_id_builder` checks valid boundaries and invalid-input image
   preservation. Advances COM-T-010/GP-17, not fleet uniqueness/authentication or
   durable assignment. Existing builder file-I/O failure handling was not expanded.

Independent read-only review found no confirmed material defect. Main integration
also tests both role-specific loader paths. Rollover fixture electrical/pressure
inputs are explicitly model-valid, not invented target sensor qualification.
No full requirement status changed; hardware, PREF-01..03, interrupted-run recovery,
persistent boot/session authority and firmware limits remain unchanged.

Clean Arm input hash:
`157b2646631d5d04e0dbbaf9e1806fb7c45a1ea42d96218597f1d15463385d69`.
ELF-verified flash/RAM: PC15584/3460, VC14192/3428, PSU10028/2828,
CCU343452/314892. VC has **144 B** flash headroom. Per-task clock state is 16 B;
reported RAM also includes linker alignment. Existing Pico SDK warning remains
unsuppressed. No new Agent Manager sessions, commit or push.

### Final Phase Closure

The earlier sanitizer attempt encountered a transient descriptor assertion in
`test_host_control_service` and stalled `test_concurrent`; it was not counted as
successful verification. The final phase repairs only these verification fixtures:
the backpressure test waits for the preceding short response's transient fd to
close while still requiring the nonreader to retain its slot and meet the original
send-deadline assertions. The concurrency fixture uses OS-assigned listeners,
one serialized owner execution thread as in production, bounded client I/O,
explicit stop/join/close and a CTest15 s timeout instead of fixed ports, competing
writers and unbounded waits. No product transport behavior or firmware limit was
changed by this cleanup. Concurrency passes five consecutive executions in EACH
host/sanitizer build; backpressure passes both focused executions and full runs.

| Final executed gate | Result |
| --- | --- |
| Werror complete host build and CTest | 213/213: 86 unit,21 integration,102 scenario,four RTOS |
| ASan+UBSan complete build and CTest, `-E 'rtos_'` | 209/209, leak detection and halt-on-error enabled |
| Registered Node suites in the complete matrix | 92 watering,18 service,15 history,12 scenario,5 network:142/142, zero skipped |
| Reconfigured clean-first Arm build, ELF-verified size summary | 4/4, unchanged budgets; not target execution tests |

Final machine-readable evidence is `/tmp/kilo/target-safety-final-host.xml`
(213 tests,0 failures,0 skipped) and `/tmp/kilo/target-safety-final-sanitize.xml`
(209 tests,0 failures,0 skipped), with retained CTest logs under the corresponding
`config-control-baseline` and `config-control-sanitize` builds. Original firmware
source-input hash and ELF totals above were reverified with the current clean
`config-control-target` build. Requirement IDs/statuses and hardware remain
unchanged. Actual FreeRTOS/hardware timing, stack peaks, physical sensing/actuation,
authenticated fleet provisioning and reboot-persistent authority remain separate
qualification gates. All three features and the last verification/evidence phase
are complete. No fourth feature/batch, commit or push was started.

## 2026-11-23 Verified Configuration Safety

Completed the three previously unfinished configuration-safety features and their
combined verification. These advance GP-01/03/09/33 and SYS-T-008/SYS-T-009/
WC-F-001/PC-F-002 without promoting full requirement statuses or changing hardware,
firmware limits, fallback preferences or interrupted-run authority.

1. `irr_config_zone_budget_feasible()` validates an identified canonical zone
   against commissioned rolling cap and capacity minus protected reserve. It uses
   checked effective per-zone/per-plant dose, not the configured volume ceiling;
   equality is allowed and OFF consumes no dose. The host binding callback uses
   it for both mutation and recovery. Inventory and recent usage are not inputs.
   Tests cover both independent limits, multiplication, overflow/sentinel/invalid
   facts, OFF, equality, empty current inventory, unchanged revision/media on
   invalid writes, and incompatible recovery without rewriting persisted bytes.
2. Network GET/success exposes its dedicated revision; POST requires exact
   `expected_revision` and strict schema. Stale edits/secret clearing return409
   before mutation. Omission preserves the secret; explicit empty clears it only
   under matching CAS. Persistent host commits synchronously publish the shared
   snapshot using existing atomic rename/file+directory fsync barriers before
   publishing credentials/revision/success. No SD history flush or on-disk format
   change is introduced. Ambiguous callback failure retains old public state and
   fences further writes AND periodic/shutdown snapshot saves. RAM readback,
   callback replacement and missing-file loads cannot clear host uncertainty;
   actual disk recovery/restart is required. Missing persistence configuration
   fails closed; explicit ephemeral mode is visibly nondurable. The winning
   validated slot is retained rather than reread unchecked. UI uses fetched CAS,
   blocks concurrent submits and requires explicit reload after stale/uncertain
   results without replay or automatic rebase.
3. `irr_standalone_program_valid()` checks bounded count, recurrence semantics and
   positive known doses independently of caller flags. Invalid loads are refused
   without replacing current state; accepted replacement clears valid/enabled.
   Empty programs may load disabled but cannot acquire AUTO authority. Readback
   validates both programs before comparison and revokes both authority flags on
   failure. Matching readback does not grant enable; invalid modes are refused.
   Active delivery still blocks loading/enable/ownership changes; validation does
   not fabricate a physical stop. Fourteen standalone cases cover boundaries,
   NULL/oversize, invalid recurrence/dose, empty/equal-invalid programs, authority
   replacement and readback failures. This is not complete target PC-only mode.

Focused CTest7/7 passed, including actual HTTP network commit immediately followed
by SIGKILL without intervening sleep/readback/shutdown, restart and stale-secret
clear refusal. Multiple commits exercise replacement, omission and clearing.
Fault tests cover publication ordering, missing/ephemeral setup, ambiguous commit,
old public state, blocked saves and actual disk reload. Five new Node cases are
registered as `test_browser_network`; other Node suites remain green. Independent
read-only review found no confirmed material defect. UI does not pre-disable from
`write_fenced`/`persistence_scope`; backend refusal remains authoritative.

| Executed final gate | Result |
| --- | --- |
| Werror host full build and CTest | 212/212: 86 unit, 20 integration, 102 scenario, four RTOS |
| ASan+UBSan full build and CTest, RTOS excluded | 208/208, leak detection and halt-on-error enabled |
| Registered Node suites | 92 watering,18 service,15 history,12 scenario,5 network:142/142, zero skipped |
| Reconfigured clean-first Arm build and ELF verification | 4/4, unchanged budgets; not target execution tests |

Final host/sanitizer suites were rerun sequentially and passed after integration.
Builds remain `/tmp/kilo/config-control-baseline`,
`/tmp/kilo/config-control-sanitize`, `/tmp/kilo/config-control-target`.
Current firmware input hash:
`39e6446466d64cf8cc8ffbe2c93cc57a774325e55a52f5e06a5dc3a102205ded`.
ELF flash/RAM remains PC15372/3428, VC14124/3404, PSU10028/2828,
CCU343444/314892. VC headroom remains212 B. Existing Pico SDK unused-parameter
warning remains unsuppressed; no limits were relaxed.

The earlier statement that network CAS lacked per-response host persistence is
superseded by this completed callback/acceptance path. SIGKILL plus fsync publication
tests do not establish measured power-loss behavior, rollback resistance, target
media or radio integration. Real browser/layout/multi-tab qualification and complete
standalone runtime/boot/budget/hardware integration remain separate. No commit,
push, new Agent Manager session or fourth batch was started. This batch is complete.

## 2026-11-23 Verified Node Command Safety

Selected on 2026-11-22 and completed after continuation: three high-impact
GP-13/14/16 software slices advancing COM-T-017, before more simulator/UI work.
Regression tests first reproduced each unsafe acceptance; no hardware, wire
payload, firmware limit or unapproved fallback preference changed.

1. PC scoped STOP in safe idle/OFF retains the existing volatile operation
   high-water as a cancellation tombstone. A delayed START for that or an older
   ID cannot energize; newer IDs still use normal admission. Repeated fencing is
   harmless and local reset preserves it. No active ID, output, fault, meter,
   stop verification or completion is fabricated/cleared. Older/mismatched STOP
   cannot disturb live work or fence its future successor. Faulted/locked or
   uncertain terminal state is not silently rearmed. A pending TX reply cannot
   block this protective fence and is never overwritten.
2. Node ingress permits only request-direction messages from master address,
   with nonzero session/sequence. All but HELLO and STOP_ALL require unicast to
   the nonmaster node. Policy runs before both ordinary and protective apply,
   including backpressured/faulted TX. Broadcast STOP_ALL invokes protection
   without allocating an ACK, avoiding simultaneous protective replies; an older
   response is retained. HELLO discovery behavior remains, not collision-qualified
   inventory. Source/token structure is not authentication or session freshness.
3. PC START replay matches original outlet, volume, absolute deadline and initial
   permit. The wire adapter canonicalizes retry-relative durations using retained
   original receipt time, including after renewal. The core refuses changed intent;
   exact retries change no meter/deadline/permit. Renewal replay requires identical
   sequence AND original duration even if both durations clamp identically. Zero,
   older and wrapped sequences are refused; UINT32_MAX has no next renewal, also
   through the convenience helper. Expiry/terminal/fault checks precede duplicate
   success. Three 64-bit context fields add 24 B RAM; no dynamic allocation/cache
   or persisted structure changed.

Twelve new Unity cases in existing `test_pc_node` (now24) and `test_node_runtime`
(now18) cover cancellation order, reset/high-water boundary, unrelated active IDs,
fault/locked/uncertain state, all message-direction/broadcast classes, nonmaster
sources, zero tokens, protection under backpressure AND faulted TX, immutable wire
and direct-core intent, changed renewal duration, sequence exhaustion, exact permit
expiry before step, real FAULT/STOPPED transitions and retained valid prior dose.
Existing clamp tests now explicitly reject different durations that produce the
same clamped expiry. Independent read-only review found no confirmed code defects;
the suggested expiry/clamp/measurement coverage was added and verified.

| Executed gate | Result |
| --- | --- |
| Werror host build/full CTest | 211/211: 86 unit, 19 integration, 102 scenario, four RTOS |
| ASan+UBSan build/full CTest, `-E 'rtos_'`, leak detection and halt-on-error | 207/207; final continuation rerun also passes |
| Registered Node suites, inside full matrix | 92 watering, 18 service, 15 history, 12 scenario: 137/137, zero skipped |
| Reconfigured, clean-first Arm build and ELF resource summary | 4/4, original limits unchanged; not target execution tests |

Builds: `/tmp/kilo/config-control-baseline`, `/tmp/kilo/config-control-sanitize`,
`/tmp/kilo/config-control-target`. Reconfiguration refreshed the source-input
manifest before the final clean Arm build; input hash:
`10a9f506490668945ec3c50a7f02fb6c613e04867cdfb185163bb3e6f2cf3889`.
Flash/RAM: PC15372/3428, VC14124/3404, PSU10028/2828,
CCU343444/314892. The common ingress guard adds 64 B VC flash; remaining VC
headroom is **212 B**. Existing Pico SDK unused-parameter warning remains
unsuppressed. Stack peak, actual UART/DE timing and physical behavior are not
qualified by these compiler/resource checks.

These are volatile live-runtime guards, not reboot-safe authority, authenticated
commands, historical result replay caching or measured hydraulic acceptance.
Boot/session establishment, target RX ring/overrun/TX-complete, bus arbitration,
physical stop/isolation and receiver result-cache integration remain outstanding.
No full requirement status flipped, no added hardware, no commit/push, no new
Agent Manager sessions and no fourth feature/batch started.

## 2026-11-22 Verified Requested Scenario Evidence

Completed exactly the three additional MVP steps selected after the master-safety
batch, then paused. This advances SIM-F-002 and GP-24/31/32, not complete simulator
or physical qualification. The old endpoint ignored input and ran a trivial
`builtin-reach`; there is now no silent substitute or `ok:true` from that path.

1. `sim/scenario/catalog.{h,cpp}` validates trusted registered YAML/config files,
   rejects symlinks/unsafe IDs/oversized or duplicate assets, sorts exact file IDs
   and pins both input texts and canonical content digests. Failure publishes no
   old/partial registry. Limits: 128 assets, 64 KiB per file, 128 assertions and
   120,000 virtual milliseconds. Declared YAML IDs are distinct metadata, not
   request paths. The repository catalog passes the focused smoke test.
2. `apps/scenario_jobs.{h,cpp}` runs the existing headless executable as a separate
   process, never `runScenario()` in the parent HAL domain. Pinned copies go into
   a private directory; no request path, shell execution or user YAML upload is
   accepted. One job is active; stdout/stderr are drained nonblocking with an 8 KiB
   per-call budget and at most 64 KiB retained. Limits request 30 s wall, 15 s CPU,
   1 s termination grace, 1 MiB per regular file, 32 fds and no core dumps. Normal
   address space is 256 MiB; ASan explicitly skips this for virtual shadow mapping.
   Requested/applied/unknown memory-limit states are distinguished. Parent fds and
   credentials/loader environment are not inherited; stdin is null, with only
   locale and sanitizer options retained. PID reservation through WNOWAIT avoids
   signalling a reused group. Cancellation/timeout/owner priority kill and reap;
   parent death kills the trusted runner. Normal cleanup removes private files;
   abrupt server death may leave bounded private scratch artifacts, never owner
   state. This is not a sandbox for untrusted code or arbitrary YAML.
3. Optional copied scenario callbacks expose catalog, exact selection/start,
   latest/scoped readback and scoped cancellation. The Simulator UI requires an
   explicit registered choice, shows the actual job/fixture identity, unknown
   progress, verified verdict and bounded captured record. It never derives a
   percentage, automatically replays POST, adopts a mismatched result or cancels a
   different job. Running tests does not pause/enable watering; owned/busy/recovering
   control is refused, and a later owner transition cancels only the model job.

Execution is explicitly opt-in: `--scenario-jobs`, or `SCENARIO_JOBS=1` for the
launcher. This also avoids catalog-parsing cost on ordinary control startup.
Disabled/missing service is 503. Main-loop polling, not GETs or the paused live
world, advances process observation. Model results always state isolated scope,
`shared_owner_coverage:false` and `physical_qualification:false`. A pass/fail
requires normal exit plus a complete untruncated report matching declared ID,
all requested assertion kinds/observations/operators/values and counts, consistent
pass flags and exit code. Runner JSON strings now escape correctly. Raw output
is byte-safe hex; display decoding is not a claim of complete artifact retention.

Tests include catalog boundaries/content pinning; actual distinct pass/fail;
GET purity; strict/stale requests; no cancellation of an old ID; timeout/escalation;
forged/truncated reports; descriptor/environment isolation; abrupt parent death and
reaping. Test-only private access cleans the crash-test scratch directory, without
a production hook. HTTP acceptance executes two different actual fixtures while
the parent world is paused, preserves its generation/time, refuses start while
owned, and preserves run/budget/clock/arming after clean-close and model execution.
The 12 new Node cases cover explicit selection, scoped IDs, false verdict/progress,
loss/readback/no replay, visible refusal, stale polls and sequential polling.

| Final executed gate | Result |
| --- | --- |
| Werror host build/full CTest | 211/211: 86 unit, 19 integration, 102 scenario, four RTOS |
| ASan+UBSan build/full CTest, `-E 'rtos_'`, leak detection and halt-on-error | 207/207; no reported sanitizer diagnostics |
| Registered Node suites | 92 watering, 18 service, 15 history, 12 scenario: 137/137, zero skipped |
| Clean-first Arm build and refreshed ELF resource summary | 4/4, original limits unchanged |

The isolated builds remain `/tmp/kilo/config-control-baseline`,
`/tmp/kilo/config-control-sanitize`, `/tmp/kilo/config-control-target`.
Two obsolete same-workspace verification builds were cleaned for temporary-space
capacity; source, persisted state, reports and current builds were preserved.
Firmware input hash remains
`5a68a2843e5ddc4a1a35d1f0aa9f09d20a99682fdf48ae2273876622a4a6be32`:
new process/UI tools are host-only. Flash/RAM: PC14872/3404, VC14060/3404,
PSU9964/2828, CCU343396/314892. VC still has **276 B** flash headroom.
Existing Pico SDK warning remains unsuppressed.

Live-owner equivalence, independent plant/conservation oracles, full fault/noise
fidelity, complete seed/trace bundles, durable job history, actual browser/layout,
target drivers/media and physical qualification remain open. Registered fixtures
and executor binary are trusted; digests/IDs are not authentication or binary
attestation. Model success grants no control, clears no fault and is not physical
acceptance. No full requirement statuses flipped, no hardware changed, no commit
or push, and no further batch started. User's combined goal is complete; paused.

## 2026-11-22 Verified Master Bounds and Token Fencing

Completed the interrupted master-safety batch before starting the user's next
three steps. These are GP-13/14/16/19 and COM-T-018 software contributions, not
qualified persistent sessions or target driver timing.

1. Master receives use at most `IRR_MASTER_RX_BUDGET` one-byte read attempts
   (82 with the current frame bound); the service shares a finite per-step budget.
   Partial frames survive budget exhaustion; zero reads do not inject zero bytes
   or manufacture idle gaps. Overreported counts latch an RX/TX contract fault
   and clear partial parsing. Invalid decoded payloads do not publish metadata or
   inflate decoded-message counts. Diagnostic counters saturate.
2. Fresh sequence allocation never wraps through zero. Zero sessions and exhausted
   counters send no bytes. A last valid token is usable; busy/rejected zero-byte
   attempts do not consume it, while partial/uncertain transmission does. Exact
   send requires a nonzero consumed token in the configured session; it neither
   allocates future tokens nor guarantees payload identity/receiver deduplication.
   The last outstanding valid reply can complete before later queued work faults.
3. Token and RX-contract faults latch the bus service, retain explicit per-request
   cancellation causes and reject later submission without session reset. Old
   buffered replies cannot become completion after the fault. Target bus faults
   fail BUS boot readiness and invoke existing ABORT/revocation. The simulator
   exposes the latched transport fault and fences before owner stepping AND after
   dispatch: exhaustion discovered by the emitted command cannot leave ownership
   live until another HTTP request. Revocation occurs once, not on every tick.

`test_master_safety` has 12 cases for continuous RX, queued/response deadlines,
partial/zero reads, malformed counts/payloads, saturation, last-token encoding,
busy/rejected/partial TX, exact-token validation, fault notifications and service
reinitialization without token reset. `test_rs485_network` checks the last valid
wire transaction then exhaustion without rollover. `test_sim_bus_fence` includes
the actual producer source and test-only private access (no production test hook)
to prove command-time exhaustion revokes within that same owner call, preserves
the durable revocation and does not report successful delivery.

| Executed gate | Result |
| --- | --- |
| Werror host build/full CTest | 207/207: 84 unit, 17 integration, 102 scenario, four RTOS |
| ASan+UBSan build/full CTest, `-E 'rtos_'`, leak detection and halt-on-error | 203/203; no reported sanitizer diagnostics |
| Existing Node regression suites | 125/125, including actual server |
| Clean-first Arm build and refreshed ELF resource summary | 4/4; original limits unchanged |

Build roots remain `/tmp/kilo/config-control-baseline`,
`/tmp/kilo/config-control-sanitize`, `/tmp/kilo/config-control-target`.
Firmware input hash:
`5a68a2843e5ddc4a1a35d1f0aa9f09d20a99682fdf48ae2273876622a4a6be32`.
Flash/RAM bytes: PC14872/3404, VC14060/3404, PSU9964/2828,
CCU343396/314892. VC headroom remains **276 bytes**. The existing Pico SDK warning
remains unsuppressed. Callback count bounds assume finite callback execution and
are not measured ISR/driver/physical stop-time evidence.

Operational limit: one configured master context has 65,535 fresh sequences.
It fails closed at exhaustion; no automatic session rotation or new authority is
invented. Default session 1 is still a bring-up/model correlation value. Qualified
boot/session handover, long-running transport renewal, raw legacy link-model
semantics, drivers/media and physical isolation remain separate gates. Full
requirement statuses are unchanged. The user authorized a subsequent three-step
MVP batch, selected only after this verification boundary.

## 2026-11-16 Verified Host Access and Retained-Request Safety

Completed the next three bounded MVP steps and paused. This advances GP-26,
COM-T-013, UI-T-004/007 and SYS-T-003 without claiming authentication or target
HTTP deployment qualification.

1. Added host-only `apps/http_access.{h,cpp}`: immutable bounded allowlisting of
   localhost/loopback, explicit bind IP and up to eight distinct DNS/IPv4 names.
   Explicit Host ports match the actual listener, including OS-assigned port zero.
   Wildcards, userinfo, malformed/ambiguous hosts and unlisted DNS rebinding names
   are refused. Bare Host remains only a documented native/default-port exception.
   Non-loopback bind requires `--allow-lan`; wildcard bind additionally requires
   explicit trusted hosts. Invalid policy returns before namespace provisioning.
   The launcher now also defaults to loopback, forwards quoted array arguments,
   requires explicit LAN settings and can inspect its command with `--dry-run`
   without starting or writing runtime state. Inspection is not full validation.
2. Added an optional shared header guard and wired it on both actual host ports
   before body handling or route/fallback dispatch. API reads, mutations and
   OPTIONS reject foreign/null/wrong-scheme origins and non-same-origin fetch
   metadata. Valid public landing GET navigation remains supported. Access denial
   identifies its transport layer and says only this request was not dispatched;
   it says nothing about an earlier attempt. Existing shared wrappers remain
   compatible and do not silently acquire host policy in unrelated embeddings.
3. Retained START now persists versioned in-flight/ambiguity metadata before POST.
   Lost replies and reload during flight remain ambiguous through later 400/409
   actor refusals. Generic/transport errors never grant discard/new-request
   permission. Only a recognized actor refusal without prior ambiguity/admission
   can offer an explicit new request. Old rejection metadata is conservative,
   not silently upgraded. Same-key response or readback matching authority, key,
   zone and revision can recover a lost operation ID without another START.
   Existing intent-ownership/provenance fences, STOP and ABORT remain available.

New tests cover Host/port/DNS grammar, bounded lists, header-only dispatch denial,
both listeners, API reads and preflight, native/same-origin compatibility, explicit
LAN and custom hosts, unchanged run/configuration/ledger after denied ABORT,
valid ABORT, early invalid-policy persistence protection and launcher quoting.
Browser regressions cover unknown earlier outcomes, later refusals, in-flight
reload/stale response, legacy metadata and qualified lost-ID recovery.

Verification corrected old fixture mismatches/races rather than weakening safety
assertions: completed/fragmented legitimate requests now have a valid Host; fd
cleanup waits a bounded interval after final bytes; the WC API fixture owns an
OS-assigned listener instead of shared port 18080, joins its server thread, and
tests early denial without sending a body the server deliberately will not read.
Final suites run with four workers within each build, separately across builds.

| Final executed gate | Result |
| --- | --- |
| Werror host build/full CTest | 205/205: 82 unit, 17 integration, 102 scenario, four RTOS |
| ASan+UBSan build/full CTest, `-E 'rtos_'`, leak detection and halt-on-error | 201/201; no reported sanitizer diagnostics |
| Registered Node suites | 92 watering, 18 service, 15 history: 125/125, zero skipped, including actual server |
| Launcher | Bash syntax and copied-script dry-run/quoting/no-state checks pass; binary policy is separately exercised over HTTP |
| Clean-first Arm build/resource summary | 4/4, original limits unchanged |

Build roots remain `/tmp/kilo/config-control-baseline`,
`/tmp/kilo/config-control-sanitize`, `/tmp/kilo/config-control-target`.
Firmware input hash remains
`e956c7c0b354beffe99ab15945c8074be90a09e5e3cb2c95efe092d60abe33cc`:
the new host-access library is not a firmware component. Flash/RAM bytes remain
PC14872/3404, VC14060/3404, PSU9964/2828, CCU342964/314892. VC headroom is
**276 bytes**; no hardware, target budget or storage schema changed. Existing
Pico SDK warning is unsuppressed.

These are containment and client-evidence improvements, not authentication, TLS,
proxy trust, session-token authorization, Internet safety, cross-tab transactions
or independent rollback protection. Native clients can forge headers. An
unconfirmed intent without qualified receipt may remain blocked pending future
audited reconciliation; it is never automatically erased or re-enabled. Browser
layout/Playwright, target transport/media/drivers and physical qualification remain
open. No full requirement statuses flipped; no commit, push or following batch.

## 2026-11-16 Verified Recent Outcomes and History

Completed the next three bounded MVP steps from `requirements/STATUS.md`,
contributing to GP-25/27/28/29 without claiming complete lifetime history.

1. Added `shared/data/operation_query.{c,h}`: a pure, allocation-free projection of
   the existing fixed operation-result slots, ordered by descending operation ID,
   four records per page. Canonical SHA-256 over identity and every projected view
   field binds continuation to logical content. No padding/native-layout hashing,
   media access, journal writes, permission checks or actuator calls occur. Changes
   to outcomes, records or identity invalidate continuation; unrelated journal
   appends do not. In-place continuation and full-slot pagination are tested.
2. Added strict `GET /api/v1/operations/history` with canonical offset/generation,
   explicit `recent_owner_projection`/incomplete coverage, exact string quantities,
   unknown/null fields and operation-local monotonic timestamps. Missing/failed
   sources never fall back to legacy logs. Source metadata and descending IDs are
   validated before responding. Stale generations return 409; malformed requests
   fail before owner access. History records omit admission/readiness action flags.
   The runtime publishes this through an optional pure callback. `/budget` also
   publishes its available owner identity so a separate ledger observation cannot
   silently be attached to another namespace's history.
3. Owner history now renders actual phases/outcomes, requested/reserved/common-
   meter/estimated/uncertain quantities and a separately identified current ledger.
   Unknown inventory is not zero; common-meter volume is not a per-plant receipt;
   conservative lifetime charge is not measured consumption or a sum of rows.
   Changed/invalid pages discard earlier rows and require explicit refresh. Missing
   or foreign ledger identity is unavailable, not substituted. Fetches are bounded,
   stale renderers cannot overwrite new views, and no history action submits work.
   Explicitly unattached legacy views retain their existing routes.

Real HTTP acceptance records an active operation, SIGKILLs the host, then verifies
the retained uncertain terminal result and rejection of the old generation. The
actual-server Node workflow also loads the new history screen after STOP/ABORT.
Unit/browser cases cover full-capacity pages, exact wide integers, unknowns, strict
queries, shrinking windows, invalid source metadata, identity changes, duplicate
IDs, independent budget failure and saturation, legacy routing and delayed replies.

| Final executed gate | Result |
| --- | --- |
| Werror host build and full CTest | 203/203: 81 unit, 16 integration, 102 scenario, four RTOS |
| ASan+UBSan build/full CTest, `-E 'rtos_'`, leak detection and halt-on-error | 199/199; no reported sanitizer diagnostics |
| Registered Node suites | 85 watering (including actual history HTTP), 18 service, 15 history: 118/118, zero skipped |
| Clean-first Arm build and refreshed ELF resource summary | 4/4, original limits unchanged |

Build roots: `/tmp/kilo/config-control-baseline`,
`/tmp/kilo/config-control-sanitize`, `/tmp/kilo/config-control-target`.
Firmware input hash:
`e956c7c0b354beffe99ab15945c8074be90a09e5e3cb2c95efe092d60abe33cc`.
Flash/RAM bytes: PC14872/3404, VC14060/3404, PSU9964/2828,
CCU342964/314892. VC still has only **276 bytes** of flash headroom. The target
build compiles the portable query but does not prove target HTTP composition or
runtime stack/timing. Existing Pico SDK warning remains unsuppressed.

This is only the current fixed result-slot projection, not enumeration of every
record retained in the journal, complete lifetime/civil-time history, SD merging,
date-range analytics or allocation of common water to individual plants. Digest
continuity is not authentication, independent rollback protection or a persistent
boot/session grant. No new storage schema or wet authority was introduced.
Playwright/browser layout, target media/drivers, physical qualification and audited
recovery remain open. Full requirement statuses remain unchanged. Paused after the
three steps without committing, pushing or starting another batch.

## 2026-11-16 Verified Policy and Service Workflows

Completed the selected three-task MVP batch after the worker usage-limit
interruptions. Existing partial work was preserved; no subsequent batch started.
This is bounded software evidence for UI-F-016/018/019 and related WC policy,
service and maintenance views, not full requirement or physical qualification.

1. Structured owner-zone controls cover the existing OFF/schedule/moisture,
   single-recurrence, dose/plant, limit, threshold/hysteresis, soak and campaign
   schema. Existing CAS remains authoritative; conflicts/uncertain responses keep
   drafts, editing does not arm, and wide quantities stay exact. Advanced JSON
   remains optional. A pure revision-pinned persisted-zone preview reuses the
   loop's claim/watermark-aware scheduler and actual owner clock/offset. OFF,
   moisture, invalid clock, pending scan and no occurrence are explicit diagnostics;
   moisture windows are never presented as scheduled doses. Preview is not a
   reservation, draft simulation, permission or new occurrence-claim mechanism.
2. Owner control screens replace unsupported AUTO/SLAVE/TEST/raw-actuator actions
   with actual run phase and deliberate clean-close/open requests. CLOSE requires
   an explicit restart-enable choice; OPEN is explicit enable. Busy refusal never
   cancels work. Ambiguous replies require readback before another deliberate
   request, with no automatic enable replay. Revoked/interrupted authority stays
   blocked. ABORT remains independently accessible; scoped STOP stays in watering.
3. Control and SSE share a pure owner projection, distinguishing unavailable,
   inhibited, incomplete eligibility and fully evidenced readiness. With no known
   blocker but incomplete checks, state is `eligibility_unknown`, not a fabricated
   ready or definitive inhibit. Maintenance reads the same owner budget/profile as
   `/budget`, preserving exact inventory/reserve/uncertainty and unavailable states.
   Unsupported wet operations remain server-refused and absent from owner UI.
   Legacy unattached views remain supported; no second maintenance ledger is used.

Recovery fixed a missing pure budget-read helper and one stale aggregate callback
initializer. Existing pump/valve response observations were restored from the
registered world source, explicitly separate from owner authority (unknown/null
without a source; valve observations electrical-only). They never fall back to
cached legacy defaults or substitute hydraulic/admission evidence. A late
maintenance response can no longer overwrite a newer observation.

Actual-server Node acceptance now checks saved-policy preview without run mutation,
owner control/SSE consistency, shared ledger quantities and direct unsupported wet
POSTs leaving the ledger unchanged. Actor HTTP checkpoint acceptance still covers
busy close, cold cycles and revoked restart; Node service tests cover explicit UI
choices, wide revisions, response loss/readback and retained safety access.

| Final executed gate | Result |
| --- | --- |
| Werror host build and full CTest | 201/201: 80 unit, 15 integration, 102 scenario, four RTOS |
| ASan+UBSan full build/CTest, `-E 'rtos_'`, leak detection and halt-on-error | 197/197; no reported sanitizer diagnostics |
| Registered Node tests | Watering 85/85 including actual server; service/control/maintenance 18/18; zero skipped |
| Clean-first Arm build and refreshed ELF resource summary | 4/4, no budget or hardware changes |

Build roots remain `/tmp/kilo/config-control-baseline`,
`/tmp/kilo/config-control-sanitize` and `/tmp/kilo/config-control-target`.
Firmware input hash:
`3af6be7f5afcf5eb93f62c1e256e900d18ac632f10db27d921d805e89c26dc08`.
Flash/RAM bytes: PC14872/3404, VC14060/3404, PSU9964/2828,
CCU342964/314892. VC flash headroom remains **276 bytes**. ARM gates do not prove
the host HTTP/frontend paths are composed on target. The existing Pico SDK warning
remains unsuppressed. Playwright/browser execution and layout remain unverified;
dependencies/binaries are absent. Physical metering/split/isolation, wet service
jobs, audited interrupted-run recovery, target drivers/media and persistent session
authority remain open. No unapproved fallback preference, new calibration,
automatic re-enable or hydraulic mode was introduced. Full requirement statuses
remain unchanged. Paused without committing or pushing.

## 2026-11-16 Verified Feedback, Validity and Readiness

Completed the explicitly approved next three software tasks in
`requirements/STATUS.md`, then paused. This contributes to COM-T-017/018,
SYS-T-004/007/018, WC-T-010/013 and WC-F-007 without closing their full contracts.

1. Added portable `wc/ccu/bus_adapter.{c,h}` over the existing bounded bus service,
   with command/operation matching, protective priority and finite queue/send
   deadlines. WC target dispatch and polling use the adapter. Simulator PC delivery
   feedback comes only from decoded PC_STATUS, never private-core completion.
   Raw Hall/model-session evidence remains separate. Target PC facts require
   runtime/source/operation checks; VC electrical observations are not physical
   position or hydraulic proof. Unqualified target boot/storage/run gates stay shut.
2. Product status reads current owner clock validity/source/age/uncertainty,
   including holdover and persistence fencing. Authorized host system time remains
   a manual source, not RTC/NTP qualification. A tested missing-driver helper gives
   target PC sensors unsupported quality and unverified isolation, without invented
   acquisition timestamps. Zero meter calibration refuses START before division;
   RENEW cannot extend authority with invalid calibration.
3. Added pure global/per-zone readiness GET diagnostics with monotonic observation
   time, revision and stable scoped inhibitors. Browser new-START inhibition uses
   known manual blockers and missing/stale/mismatched snapshots; arm, same-key
   retry/lookup, STOP and ABORT remain available. Calendar-only clock diagnostics
   do not block manual monotonic watering. Five-second freshness, three-second
   requests and sequential two-second polling cannot freshen repeated old samples.
   P1/P2 intent/provenance protections remain covered. Eligibility is explicitly
   incomplete, not permission or reservation; admission rechecks current conditions.

Actual HTTP checks cover clock projection, pure disarmed reads, unknown/invalid
zone queries and revoked diagnostics. All readiness reasons plus maximum-width
numbers fit the fixed response buffer. Concurrent verification exposed the old
bridge fixture's PID-derived port race: it now retains OS-assigned bound listeners
before starting its thread instead of assuming a sleep means readiness. Both full
reruns passed after this test-only correction. Backend review found no actionable
regression; dedicated full target-feedback-shim harness coverage remains limited.

| Final executed gate | Result |
| --- | --- |
| Werror host build and full CTest | 200/200: 80 unit, 14 integration, 102 scenario, four RTOS |
| ASan+UBSan build/full CTest, `-E 'rtos_'`, leak detection and halt-on-error | 196/196; no reported sanitizer diagnostics |
| Node watering/readiness regressions inside CTest | 48/48, zero skipped, including real-server arm/retry/reload/STOP/ABORT |
| Clean-first Arm build and ELF-verified resource summary | 4/4, no limits relaxed; existing Pico SDK warning unsuppressed |

Builds: `/tmp/kilo/config-control-baseline`, `/tmp/kilo/config-control-sanitize`,
`/tmp/kilo/config-control-target`. Firmware input hash:
`e7578e56db2646ec52f23d59497a3c1991282d4c49ab68b988279d798dbedda4`.
Flash/RAM bytes: PC14872/3404, VC14060/3404, PSU9964/2828,
CCU342964/314892. VC is unchanged with only **276 bytes** of flash headroom.
The authored 26 Playwright cases were syntax-checked, not executed: browser
dependencies/binaries are absent, so browser/layout qualification is open.
Persistent sessions, independent boot authority, actual UART/media/sensor bindings,
measured timing and hydraulic qualification remain planned/gated. No full
requirement statuses flipped, hardware changed, or following batch started.

## 2026-11-16 Verified MVP Integration and Node Safety Trio

Completed the next three prioritized software tasks from `requirements/STATUS.md`:

1. COM-T-018/SYS-T-019/020/VC-T-007: allocation-free node servicing processes at
   most 32 RX bytes per tick, retains parser state and partial-response suffixes,
   makes at most one TX attempt per tick and refuses unsafe dispatch without
   response capacity. Scoped/protective STOP still reaches the core without
   overwriting a retained response; its counter is dispatch-without-ACK, not proof
   of acceptance or physical delivery. Invalid transport counts fail closed.
2. VC-T-007/COM-T-017: identified VC OPEN/CLOSE/RENEW enforce an immutable local
   hard deadline, operation high-water fence, exact duplicate OPEN intent and
   renewal sequencing. Expiry wins before commands/status. Cached sender retries
   preserve the original payload even after busyness or a lost result. Protective
   STOP remains independent. Energized-time accounting now survives pre-dispatch
   expiry/CLOSE, credits once, ignores backwards timestamps and saturates safely.
3. COM-T-017/VC-F-002/004/PC-T-005/007: PC/VC command-result frames distinguish
   acceptance/refusal and correlate command/operation plus source, destination,
   session and sequence. Simulator exchange uses decoded replies, never receipt
   counters; missing/torn ACK remains uncertain after actual acceptance. VC status
   describes electrical/lease/fault state and explicitly unknown mechanical position.
   Target producers use the compatible catalog but ignore unqualified inbound
   progress until a real transaction arbiter is connected. No boot/run gate bypass.

Integrated verification also closes the inherited host/UI software slice: bounded
nonblocking HTTP (eight slots, finite buffers and deadlines), monotonic 10 ms
interactive pacing, distinct keyed/scoped STOP vs global ABORT, committed durable
revocation, typed browser CAS/arm/start/read/stop/abort, and authority-bound retained
request identity. Stale 200/400/409 responses cannot overwrite newer intent;
wrong/missing authority/key/zone/revision cannot resolve it or authorize targeted
STOP. Browser checks are not cross-tab transactions, server-replacement locks,
authentication or rollback protection.

The first integrated run caught a real VC-to-PC bus-boundary regression: a listener
could concatenate stale reply bytes with the next request. Exchange now drains and
finalizes every parser boundary before transmitting; timed-out responses remain
retained. Runtime fixtures likewise wait one idle/core-progress beat and assert
the complete correlated result. Review additionally caught changed target OPEN
retry intent and lost final energized-time credit; both have strict regressions.
PC wire prevalidation now rejects zero calibration/invalid or overflowed time before
core division/actuation. No existing pump/delivery/reclaim assertions were weakened.

Final executed checks, after refreshing CMake configuration and firmware inputs:

| Gate | Result |
| --- | --- |
| Werror build and full host CTest, `/tmp/kilo/config-control-baseline` | 199/199 pass: 79 unit, 14 integration, 102 scenario, four RTOS |
| ASan+UBSan build/CTest, `/tmp/kilo/config-control-sanitize`, `-E 'rtos_'`, `ASAN_OPTIONS=detect_leaks=1`, `UBSAN_OPTIONS=halt_on_error=1` | 195/195 pass; no reported sanitizer diagnostics |
| Browser logic and actual HTTP in the registered Node test | 37/37 pass, zero skipped, including authority-bound retry/reload, scoped STOP and global ABORT |
| Clean-first Arm compilation, refreshed configuration and ELF resource summary | 4/4 targets pass; original application limits unchanged |

One sanitizer fixture initially assumed minified assets although Debug serves
source directly. CTest now supplies the actual configured asset root for its
temporary backpressure fixture; the complete suites passed again in both modes.
VC STOP_ALL retained time helpers that exposed missing target linkage; the VC image
now explicitly links `shared/control/time.c` and `units.c`.

| Image | Flash Bytes / Limit | RAM Bytes / Limit |
| --- | --- | --- |
| PC | 14892 / 47104 | 3404 / 8192 |
| VC | 14060 / 14336 | 3404 / 8192 |
| PSU | 9964 / 14336 | 2828 / 8192 |
| CCU | 338652 / 4194304 | 313828 / 524288 |

VC flash headroom is only **276 bytes**. Current-source firmware input hash:
`becf51714d12239fe9d41c9fdd16606e7668b0ea765c022df906de4a8469f078`.
The earlier clean-checkpoint HTTP acceptance also passes against these integrated
binaries. Full requirement statuses remain unchanged: persistent session admission,
target media/UART/HTTP/actuator/sensor composition, measured timing and hydraulic
qualification remain open. Playwright/browser dependencies are absent; authored
browser cases and layout are unexecuted. The existing Pico SDK unused-parameter
warning is unsuppressed. No commit/push or subsequent batch; paused here.

## 2026-11-15 Verified Clean Checkpoints and Qualified Host Restart

Completed `plans/clean-control-checkpoint-plan.md` as a portable/host-model step
contributing to SYS-T-005/SYS-T-009 and GP-11, not full target/physical closure.
V2 independent run tokens, durable CLOSE/revocation, final policy snapshots and
canonical SHA-256 configuration/qualification bindings preserve retained history.
Session-bound certificates reject stale/wrong-scope/contradictory evidence and
cannot bootstrap again after known dispatch. Electrical ACK is not hydraulic proof.
The actual host requires explicit model qualification and a fresh OS nonce;
profile presence, idle state and operation correlation never imply fresh evidence.

Typed owner HTTP exposes run diagnostics and strict clean-close/clean-open.
Desired-disabled restart remains frozen; desired-enabled cold restart needs fresh
checks and durable OPEN before ownership. Revoked/unclean histories stay fenced.
Offline compaction now supplies canonical checkpoint validation for both images,
fixing a real integration refusal discovered by the new lifecycle acceptance test.

`test_clean_control_http` verifies actual delivery, busy-CLOSE refusal without
canceling delivery, three cold CLOSE/OPEN cycles, compaction between cycles,
retained IDs/keys/inventory/charges, desired-disabled explicit enable, durable
CLOSED abort and unqualified-profile refusal. CLOSED cold ledger readiness is
staged until OPEN, independently of its preserved balance. Revoked cold clean-open
returns storage failure with readable revoked diagnostics, never live ownership.

| Final executed gate | Result |
| --- | --- |
| Werror build/full CTest in `/tmp/kilo/config-control-baseline` | 197/197 pass: 79 unit, 12 integration, 102 scenario, four RTOS |
| ASan+UBSan build/CTest in `/tmp/kilo/config-control-sanitize`, `-E 'rtos_'`, leak detection and halt-on-error | 193/193 pass; no reported sanitizer diagnostics |
| Clean-first Arm build and `cmake/size_summary.cmake` | 4/4 ELF resource gates pass |

The first sanitizer run hit `/tmp` ENOSPC in a persistence fixture. Cleaning only
the current sanitizer build and rebuilding with `-g1` resolved capacity; the full
suite then passed. Existing Pico SDK unused-parameter warning remains unsuppressed.
Firmware input hash:
`782c009159c30c390557083eb4f5d55b1d55f3e36979ae08618d3d4bb649ae08`.
Flash/RAM bytes: PC 13480/3388; VC 11636/3340; PSU 8856/2828;
CCU 337660/313828. This is not physical hydraulics, target HTTP/media/peripheral
composition, actual stack/latency or rollback qualification. Requirement statuses
remain unchanged. Stopped after this step as requested.

## 2026-11-15 Verified Offline Publication and Scoped Journal Closure

Implemented the phase in `plans/offline-control-compaction-plan.md`. Maintenance
uses shared pure normalized-entry projection and immutable configuration-aware
policy validation, not a live runtime. It validates profile/config/clock/journal
under directory and actual-media inode locks before creating a private sibling.
It never calls normal operation attachment, budget rebase/reconciliation, recovery
classification, clock sync, provisioning, first-run enable or HTTP callbacks.

The publisher exports into blank disjoint storage, reopens it independently, checks
the planned stream/tail and cold semantics, and rechecks source/temp identity before
atomic publication. Required parent-directory sync/close and both published-journal
descriptor closes precede success. A review-discovered unchecked late journal close
is fixed: each FD is invalidated before its checked close, both are attempted, no
double-close occurs, and any late error reports durability uncertainty with no
rollback. The verified export summary remains available under that uncertainty.

Actual `--compact-control` is an early-exit persistent maintenance mode, before
simulator/API/snapshot/runtime recovery initialization. Missing namespaces, stale or
foreign temps, execution/provision/enable options and aliases are refused. Normal
startup reserves the temp namespace too. Successful publication never continues on
an old FD, changes a run guard or grants authority; ordinary cold startup still
applies conservative recovery.

Verification covers 13 unit groups with five prepublication faults, four postrename
uncertainty faults and deterministic child termination before rename, after rename
and after directory sync. Exact-once published FD closes are asserted. Actual CLI
tests verify retained keys/high-water/hazards, no-gain compaction, source/nonpolicy
state preservation, fresh reopen and no implicit rebase/refill/guard/HTTP side effects.
Shared pure-validation fixtures and existing runtime/config tests remain passing.

**Final executed gates after the close correction:**

| Gate | Actual result |
| --- | --- |
| Werror full host build/CTest in `/tmp/kilo/config-control-baseline` | **194/194 pass**: 77 unit, 11 integration, 102 scenario, four RTOS |
| Full ASan+UBSan build in `/tmp/kilo/config-control-sanitize`, leak detection and halt-on-error, RTOS excluded | **190/190 pass**, no reported sanitizer diagnostics |
| Reconfigured clean-first Arm cross-build and ELF-remeasured resource summary | **4/4 pass** |

Fresh input identity:
`418c915dda6ebe2a419f9e241f9a2bb6018ef950335eec20d587249e4b0e01e9`.
Flash/RAM bytes: PC 13480/3388; VC 11636/3340; PSU 8856/2828;
CCU 335012/310316. These configured images do not qualify unfinished target
HTTP/media/peripheral services, actual stack/latency or physical hydraulics. The
existing Pico SDK unused-parameter warning remains unsuppressed.

Independent clause audit supports marking **FLS-T-005 implemented within its exact
host-simulation journal contract**: durable lifecycle records, never-reused IDs in
retained validated history, retained keys, boot guarding, bounded compaction and
interrupted aborted/uncertain recovery without remaining-dose replay. Evidence
does not close all of GP-11, SYS-T-005/SYS-T-009 or target/physical qualification.
Independent expected identity is required; malicious whole-state rollback immunity
is not claimed. Missing/corrupt state is refused, never automatically reprovisioned.

The next proposed contract is `plans/clean-control-checkpoint-plan.md`, including
independent run-token high-water, qualified quiescence, fresh sessions, complete
policy checkpointing and monotonic revocation even while CLOSED. No such CLOSE or
audited re-enable is implied by the publisher or scoped FLS-T-005 status.

## 2026-11-15 Shared Budget, Isolation Evidence and Compact Export

Verified normal-irrigation milestones advance SYS-T-005, SYS-T-006, WC-T-003,
WC-T-004 and FLS-T-005; full requirement statuses remain planned where their
remaining contracts or physical qualification are incomplete.

- V5 ADMIT uses a 121-byte payload to commit the operation ID, actual shared water
  reservation, frozen profile ID and accounting class atomically. Kind10 profile,
  inventory and REBASE events use the same journal writer. No separate durable
  reservation can orphan or reuse a not-yet-admitted ID.
- All 16 ledger slots recover independently of eight cached operation outcomes.
  A committed pre-dispatch cancellation refunds shared water only; dispatched work
  settles qualified common-meter evidence or conservatively fences exposure.
  Local policy debits are not silently refunded. Explicit initial inventory is
  applied only during first provisioning; profile changes do not refill on reopen.
- Runtime requires an explicit profile/inventory and budget preflight before local
  schedule/moisture debits. Default production meter qualification is false. The
  schema `2` host composition supplies explicit capacities/reserve/zone limits and
  publishes readonly `/api/v1/budget` with unknown inventory as null and lifetime
  accounting clearly labeled conservative, not measured consumption.
- VC close ACK is electrical evidence only. Qualified hydraulic observation now
  additionally requires fresh distinct common Hall-counter samples after stop and
  electrical closure, spanning explicit quiet/sample-age bounds. Counter changes,
  wrap, stale/replayed/future/pre-stop or contradictory samples fail closed.
  Observation state resets per operation. STOP/CLOSE and observation timeouts remain
  bounded; absent qualification preserves electrical isolation and unknown water.
- The live simulated PC input supplies the counter and its actual acquisition time,
  including after STOP; lookup does not manufacture freshness. The model remains
  synthetic/partly command-coupled and does not qualify physical metering or the
  hydraulic environment. Positive fixtures explicitly opt into synthetic proof;
  negative fixtures retain missing/invalid evidence instead of fabricating a pass.
- `operation_compact` is a portable offline exporter only. It validates full source
  history, removes only superseded complete approved V1 policy snapshots, preserves
  every other payload/order/key/ID/guard/budget event, and verifies the complete
  destination stream and cold semantics before publishing a summary. Source is
  never erased/written and no runtime generation is adopted. Mandatory history may
  still exhaust capacity. Host atomic publication/adoption remains separate work.

Independent review exposed and fixed three concrete defects: terminal construction
overwrote unknown residual water with zero; opaque backend contexts could alias
export scratch storage before validation; and invalid combined observation timing
could provision media before rejection. Regressions preserve negative uncertainty,
assert zero I/O and unchanged bytes for the context-alias matrix, reject four timing
boundary variants without media/lock creation, and allow corrected provisioning.
The actual-server test additionally verifies qualified settlement against reported
common-meter volume and no extra charge on duplicate retry. It waits within the
declared runtime/observation bound rather than assuming a delivery rate.

Independent bounded follow-up review confirmed the context-alias and combined-time
corrections with no residual high/medium finding; isolation review likewise found
no high/medium issue after the uncertainty-assignment correction. Review results do
not independently reproduce every full verification gate below.

**Executed final gates after these corrections:**

| Gate | Actual result |
| --- | --- |
| Werror host build and full CTest in `/tmp/kilo/config-control-baseline` | **192/192 pass**: 76 unit, 10 integration, 102 scenario, four RTOS |
| Full instrumented build in `/tmp/kilo/config-control-sanitize`; `ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 ctest ... -E 'rtos_' --output-on-failure --parallel 4` | **188/188 pass**, no reported sanitizer diagnostics; RTOS excluded |
| Reconfigured clean-first Arm cross-build and `size_summary.cmake` ELF remeasurement | **4/4 resource gates pass** |

Fresh firmware input identity:
`5637cd961d8941687f02cf428ec569fb8ed1c1f764c2106f98044478a13f1cc5`.
Flash/RAM bytes: PC 13480/3388; VC 11636/3340; PSU 8856/2828;
CCU 335012/310316. These configured linked images still do not qualify unfinished
target HTTP/media/peripheral services, measured stacks, bus timing or physical
isolation. The unchanged Pico SDK unused-parameter warning remains unsuppressed.

Remaining contracts include wet maintenance/self-test integration, measured refill
and unknown-water reconciliation, coordinated profile/policy migration, complete
clean checkpoints/audited cold re-enable, safe host compacted-generation publication,
full typed UI/protocol consumers and target/hydraulic qualification. None is marked
implemented merely because these host milestones and resource gates pass.

## 2026-11-14 Durable Key and Policy Admission (Verified Bounded Milestone)

SYS-T-003, SYS-T-005 and FLS-T-005 remain **planned**; see
`plans/durable-operation-implementation-plan.md` for complete batch scope.

- V4 admission records retain nonzero 128-bit client keys and canonical intent.
  Existing supported admission/dispatch/terminal records remain readable. Duplicate
  lookup scans retained journal bytes beyond the eight-entry cache and returns the
  original operation, including suspended recovery, without a new admission.
- Runtime `startClientOperation` supplies stable-zone/revision/key intent to the
  same owner. Actual HTTP operations expose lossless IDs/volumes, original retry
  outcomes, readiness and uncertain measurements. The adapter does not pre-empt
  owner retry lookup based on admission readiness; safe scoped STOP stays available.
- Strict 80-byte V1 `OP_POLICY` records use kind9 and the same journal writer.
  Actual local moisture debits and schedule claims precede ADMIT; barrier failures
  fence dispatch. Replay conservatively retains unknown-downtime restrictions.
  This does not implement a complete shared-tank settlement/checkpoint/compactor.
- Actual launched testing covers durable keyed acknowledgement, identical retry,
  mismatched intent, SIGKILL during physical delivery, original terminal uncertain
  retry on cold recovery and refusal of a new key while suspended. A separate
  scoped-stop case reaches actual PC output and terminal readback, not merely an
  accepted request. Fresh concurrent client requests are conservatively refused.
- Explicit mapping of `StopOperationResult` fixed a server integration compilation
  error without misreporting physical completion. Terminal enum is10; uncertain is
  outcome4, not phase4. HTTP assertions now check both dimensions separately.

Intermediate worker evidence: primitive Werror3/3 and focused sanitizer6/6 passed;
the integrated worker full191/191 passed before independent-review fixes and later
parent HTTP changes. Parent startup/keyed-HTTP/operation-adapter focus3/3 passed
before the new two-zone review regression. These are **not final merged results**.

Independent review found three missed sequences: unrelated-zone edits left stale
admission revision evidence, durably cancelled/aborted moisture work retained its
pending latch, and repeated configuration edits could lose conservative moisture
restrictions on restart. Fixes add full retained operation-ID lookup, global
revision consistency, durable terminal reconciliation and conservative refusal of
restriction-changing edits until coordinated persistence exists. The pending latch
only clears after confirmed durable terminal evidence; failed appends hold it, and
confirmed cancellation does not refund already-debited moisture buckets.

Six new runtime regressions bring that executable to 92 cases. Three new store
regressions cover evicted/unkeyed terminal lookup, suspended reads, corrupt/foreign
records, I/O fencing, output preservation and validation-only policy callbacks.
Actual launched HTTP also tests an unrelated zone edit before a live admission,
matching revision 2 retry, rejection of a different concurrent client key, wrong-ID
STOP isolation, accepted active STOP followed by terminal/model-PC-off readback,
and post-SIGKILL original uncertain outcome without re-admission.

**Final merged executed gates (2026-11-14):**

| Gate | Command/context | Actual result |
| --- | --- | --- |
| Warnings-as-errors host | Build `/tmp/kilo/config-control-baseline`; full CTest `--output-on-failure --parallel 4` | **191/191 pass**: 75 unit, 10 integration, 102 scenario, four RTOS |
| ASan+UBSan host | Build `/tmp/kilo/config-control-sanitize`; `ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 ctest ... -E 'rtos_' --output-on-failure --parallel 4` | **187/187 pass**, no reported sanitizer diagnostics; RTOS excluded |
| Firmware resource freshness | Reconfigure `/tmp/kilo/config-control-target` with unchanged absolute Arm toolchain, `MinSizeRel`, `pico2_w`; clean-first build; `cmake -DJSON_DIR=/tmp/kilo/config-control-target/firmware -P cmake/size_summary.cmake` | **4/4 pass**, reports remeasured against fresh ELFs |

Fresh resource input identity:
`34eecf969ea8cd224280c353e1af1a81bf8da303dfb384e6ba851c93bb583b46`.
Reported flash/RAM bytes: PC 13480/3388; VC 11636/3340; PSU 8856/2828;
CCU 329900/304044. These are the configured linked images, not a claim that the
unfinished target HTTP/media/peripheral services or physical response are qualified.
The clean build also emits the existing Pico SDK unused-parameter warning; no
third-party warning suppression or source modification was introduced.

Independent follow-up review confirmed all three corrections and found no further
high/medium issue in that bounded scope. It independently reran runtime/store 2/2,
not the full gates. Passing regressions/review never establish complete contracts.

Remaining whole contracts include shared-tank reservation/terminal settlement,
complete clean checkpoints and audited cold re-enable, bounded compaction, complete
UI/protocol consumption and qualified worst-case synchronous-I/O timing. Cold old
runs remain inhibited. No clean marker, destructive formatting or hardware change
was introduced to bypass these gates.

## 2026-11-14 Launched Shared-Owner Configuration and Recovery

SYS-T-008/WC-F-001/WC-F-002 and SYS-T-009/FLS-T-013/FLS-T-014 now have a launched
host milestone, not just portable primitives. Full requirement statuses remain
planned for the applicable remaining contracts and target qualification.

- Removed the simulator's independent watering runtime/fingerprint rebuild,
  topology-derived plans, automatic arming and epoch-zero clock authority. One
  borrowed `CcuRuntime` handles configuration, policy and correlated commands.
- Added strict callback-only configuration HTTP with lossless wide values, CAS,
  four-record pagination, read-only snapshots and explicit current/effective
  revision/readiness. Unsupported legacy stores and raw actuation paths cannot
  shadow the attached owner. STOP/close remain available; refused callbacks no
  longer return success and watering responses exclude trailing NUL bytes.
- Added explicit persistent/default/ephemeral startup and bounded synthetic
  control profiles, stable paged-media objects, explicit all-absent provisioning,
  outside-journal identity and conservative interrupted-run guards. Actual
  discovered identity/address mapping supplies host-model identity/bus evidence;
  a profile alone does not. Control clock timestamps use the same virtual HAL.
- Startup preflights canonical names and inode aliases among compatibility
  snapshots, both locks, SD, profile and control media. Actual control descriptors
  require regular single-link identity/size checks and lifetime exclusive inode
  locks. Cross-directory hardlinks/renames cannot create competing owners.
- Actual HTTP testing exposed stale fixture pump/valve hints: `/control` now
  projects actual PC output pins, not inferred queue/flow state. PC feedback is
  still a simulator controller-core adapter, not physically wire-qualified status.
- Interrupted-operation startup now attaches clock/configuration before operation
  recovery queues isolation commands. This permits disarmed readback and safe
  recovery rather than refusing configuration installation because recovery is busy.

**Executed merged verification before the next operation batch:**
`ctest --test-dir /tmp/kilo/config-control-baseline --output-on-failure --parallel 4`
passed **190/190**: 74 unit, 10 integration, 102 scenario and four RTOS entries.
Actual `test_host_owner_http` commits over HTTP, verifies CAS/no-op and bypass
rejection, kills before any compatibility snapshot, recovers the effective
configuration from durable bytes, explicitly arms and reaches actual PC output,
then kills an active run and verifies disarmed/non-replayed recovery. It enables
optional clock storage to cover attachment order. This is synthetic host evidence,
not physical irrigation safety or target peripheral qualification.

Independent review findings about namespace collisions, missing identity evidence,
legacy manual dose, output projection and recovery order were fixed. Focused
adapter tests passed 13 cases; host composition/inode tests passed 14 cases with
Werror and ASan/UBSan. Full merged sanitizer/resource results must be rerun after
the operation batch; earlier 186/182 counts below are historical results only.

Remaining scope includes arbitrary legacy migration, complete typed product UI,
structural policy epochs, audited clean/cold enable, durable policy recovery and
compaction, fully correlated wire feedback, feasible target media/peripherals and
physical qualification. See `plans/durable-operation-implementation-plan.md` for
the next selected trio SYS-T-003/SYS-T-005/FLS-T-005. Its changes are in progress,
not covered by the preceding 190-test binary run.

## 2026-11-14 Configuration-to-Control Owner Slice (Verified Portable Milestone)

Requirements: SYS-T-008, WC-F-001, WC-F-002 remain **planned**. This is a portable
milestone, not complete production integration or hardware qualification.

`CcuRuntime` now attaches the existing typed service with caller-owned recovery
staging, region/alias validation, owner-thread CAS CRUD and diagnostic snapshots.
Recovered entries install disarmed; runtime projection prepares before durable
commit, and ambiguous commits fence automatic/manual admission. Safe edits retain
policy history, no-ops and abort/suspension state. Unsafe active/queued/recovery
or history-resetting structural edits are refused. Checked dose basis, explicit
soil bindings and stable identity/revision propagate into requests.

The service now shares the existing 36-destination logical bound. One PC with
32 trunk VCs and three VC-less pyramid outlets recovers all 35 identities. Checked
eight-plant binary pyramid groups use the existing byte-sized count; actual split
and calibration remain commissioned evidence, not equal-distribution guarantees.
Legacy lane/VC inputs now reject numeric narrowing overflow and inconsistent
merged pressure bounds before mutation; this is not an ownership migration.

| Executed intermediate verification | Actual result | Qualification |
| --- | --- | --- |
| `/tmp/kilo/config-control-baseline` merged host build/full CTest | 185/185 pass: 71 unit, 8 integration, 102 scenario, 4 RTOS entries | Before independent review fixes |
| `/tmp/kilo/config-control-host` worker host suite | 185/185 pass | Portable slice only |
| `/tmp/kilo/config-owner-sanitize` focused ASan+UBSan | 5/5 pass | Before review fixes |
| `/tmp/kilo/config-validation-host` warnings-as-errors API focus | 4/4 pass: API JSON, API, persistence, config-fault targets | Four added atomic range tests; 12 JSON test cases |
| `/tmp/kilo/config-control-sanitize` baseline ASan+UBSan | 181/181 pass, RTOS excluded | Baseline, not final changed-code evidence |
| `/tmp/kilo/config-control-target` initial cross-build/resource gates | All four configured images pass | Baseline before final owner/group changes |
| `python3 tools/requirements_status.py --check` | Existing linked dashboard reproduced | Generator retains requirement/GS/GP links and source-line anchors |

Independent review found equal permit/deadline allowances prevented PC dispatch
after positive setup time, and idle OFF-entry evaluation prevented later policy
enable. Both are fixed: typed requests opt into shrinking their pre-dispatch permit
to the remaining original deadline/window, without extending either or changing an
already dispatched grant; legacy fixed permits remain unchanged. OFF entries only
acquire history when an actual policy is evaluated. New regressions advance through
VC acknowledgement to actual PC start, test VC-less and moisture/schedule paths,
queue delays, deadline boundaries, grant immutability and same-owner OFF enabling.

Final merged execution (after these fixes and persistence changes below):

- `/tmp/kilo/config-control-baseline`: build then full CTest **186/186 pass**,
  comprising 71 unit, 9 integration, 102 scenario and four RTOS entries.
- `/tmp/kilo/config-control-sanitize`: Debug, C/C++
  `-fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie` and executable
  `-fsanitize=address,undefined -no-pie`; build then
  `ctest --test-dir /tmp/kilo/config-control-sanitize -E 'rtos_' --output-on-failure
  --no-tests=error --parallel 4`: **182/182 pass**, no reported sanitizer errors.
- `/tmp/kilo/config-control-target`: `MinSizeRel`, existing Arm toolchain,
  `pico2_w`; all four fresh size gates pass. Reported flash/RAM: CCU
  325972/303548 B; PSU 8856/2828 B; PC 13480/3388 B; VC 11636/3340 B. Input hash
  `d92c01eedcc3689e51f1b93022ed199cc7d548e13933929d65822308b339e64e`.
  Static linked images still omit incomplete production-service integration;
  these values are not complete-product or physical-qualification evidence.

Remaining software gates: production HTTP/host/firmware owner routing, explicit
legacy migration, history-preserving structural transitions, append-only journal
maintenance, durable occurrence/budget recovery and feasible target media wiring.
Stable commissioned bindings and capability validation remain explicit inputs;
no physical identity/limits are invented. Existing mutable coordinator ports are
trusted internal composition interfaces. Unrelated media wrappers cannot prove
physical disjointness without stable media identity and validated partitioning.
Physical meter/split accuracy, acquisition timing, actual media interruption,
target stacks and latency remain separate evidence gates.

## 2026-11-14 Host Persistence Adapter and Refusal Milestones

Requirements: SYS-T-009, FLS-T-013 and FLS-T-014 remain **planned**. Concrete scope
and full remaining gates are in `plans/host-persistence-implementation-plan.md`.

- `file_media` distinguishes ENOENT from errors, rejects invalid/callback-backed
  bindings, requires exact image size and a successful close before publishing
  any bytes. SD uses the same adapter instead of maintaining weaker duplicate code.
- Snapshot publication uses unique sibling temporary files and propagates write,
  flush, file fsync/close, rename and required parent-directory open/fsync/close
  failures. A post-rename error is ambiguous: new bytes can be visible despite
  failure, and no rollback or physical durability is promised.
- `test_file_media` uses test-executable-only linker wrapping, not production
  fault endpoints. Its 17 cases cover both adapters, error boundaries, real reopened
  bytes, temp cleanup, isolated paths and interleaved same-path publications.
- WiFi credential updates stage candidates, sync/read back the inactive slot,
  publish only on success and fence retries after ambiguous writes. Exhausted
  counters cannot wrap. HTTP failures return 500 without publishing the candidate
  or exposing secrets. Explicit snapshot save no longer mutates credential slots
  after saving the backing image. These are RAM-media consistency guarantees,
  not per-response process-crash durability.
- Host startup refuses unreadable/corrupt/oversized existing state instead of
  serving and later overwriting it with seeded defaults. A finite subprocess test
  verifies empty, truncated, oversized and ENOTDIR inputs preserve rejected bytes
  and never reach the listening state. Missing first-use images remain distinct.
- Removed the misleading server comment that periodic five-second saves guarantee
  acknowledgement durability. Production per-response owner/media routing remains
  unfinished; settings are not declared durable merely because a snapshot exists.

Adapter worker: warnings-as-errors focus **4/4 CTest / 39 Unity cases pass** before
the parent's three new network cases; ASan+UBSan adapter **17/17 cases pass**.
Parent startup/network focus **2/2 CTest pass**; full merged and sanitizer results
are the 186/186 and 182/182 runs above. Existing host paged-media process-kill
tests remain component evidence; product acknowledgement-to-kill recovery is not
claimed. FLS-T-013 still requires production namespaces and complete media-profile
coverage; FLS-T-014 still requires integrated journal reopen and product-boundary
recovery; SYS-T-009 still requires actual acknowledged durable owner composition.

## 2026-11-07 GP-10 Durable Media Layout and Region Views
### Requirements: FLS-T-004, FLS-T-009

- Added `shared/data/layout_manifest.{h,c}`, an immutable, versioned, redundant
  layout manifest over two caller-selected 512-byte slots. The explicit
  little-endian schema records generation, media geometry (kind/size/erase unit)
  and up to eight disjoint regions with per-region essential/optional flags and a
  byte-journal role. FRAM/NOR/SD geometries are supported honestly; MCU 4 KB pages
  and 512-byte slots are rejected, and the byte-journal role requires FRAM/erase 1.
  Bounds, alignment, unit divisibility, duplicate IDs and overlap (including both
  metadata slots) are validated. CRC24 detects damage, not rollback or authenticity.
- Recovery never falls back to an older slot: a CRC-valid but schema-incompatible,
  structural-invalid or conflicting redundant copy is a hard fence, a torn tail
  fences rather than selecting an older prefix, and two fully erased slots return
  EMPTY with `provision_allowed` instead of auto-formatting. Provisioning is
  first-write-only; refresh is CAS-gated (mandatory current generation), re-verifies
  the live slot and validates the inactive slot before erasing it, so a valid-but-
  incompatible backup introduced after recovery is preserved as evidence rather
  than silently overwritten. Commit erases the inactive slot, syncs, writes, syncs
  and read-backs all 512 bytes before publishing a new active generation.
- Added `shared/data/media_region.{h,c}`, a bounded borrowed view of one verified
  manifest region. It pins the parent media identity (ops/ctx/backing, kind, size,
  erase unit and the backend incarnation stamp), the persisted generation and the
  verification epoch. Every read/write/erase/sync re-verifies that identity before
  forwarding, preserves the parent's storage physics (alignment, program direction,
  fault injection) and bounds-checks against the region length. It owns no descriptor
  or buffer. A journal bound to a view cannot append past its manifest region.
- Storage identity is fail-closed: layout captures the media incarnation, and media
  verification epochs are drawn from a process-global monotonic source, so closing/
  reopening the same file media object at the same address, replacing a parent, or
  re-initializing the store while a view borrows it all leave the old view invalid
  rather than silently retargeting it. Rebinding is explicit and only after
  dependents are stopped; there is no implicit re-enable, arming or migration.
- Host durability is exercised without treating close() as the boundary: a forked
  child creates a manifest plus a journal region, writes a checkpoint, acknowledges,
  and is then `SIGKILL`ed; the parent reopens the file, recovers the manifest and
  reads the acknowledged record back. This confirms forced termination after an
  acknowledged durable commit retains it, bounded to file-backed FRAM geometry.
- An independent review raised three fail-closed gaps (same-address reopen, live
  inactive-slot corruption, and store re-initialization resurrecting a stale view).
  The first two were already covered; the third was closed by the global epoch
  source. Regressions were added for all three, plus the SIGKILL round trip.
- Verification: full host build and CTest pass 185/185 (71 unit, 8 integration,
  102 scenario, 4 RTOS entries). The manifest suite (14 cases) covers 512 refresh
  and first-provision torn-write positions, malformed/newer/conflicting copies,
  geometry, capacity/roles, CAS/exhaustion, media identity, post-write sync/read
  ambiguity and live incompatible-backup preservation; the region suite (8 cases)
  covers binding/bounds/physics/errors/rebind/reopen/reinit/journal bounds.
  Cross-compiled firmware gates pass unchanged in effect (325628 text / 296980 BSS,
  43% configured RAM headroom). Host/target sizes: manifest snapshot 168/168 B,
  store 248/232 B, workspace 1024/1024 B, region view 176/136 B. No downloads, new
  build trees, target heap or `/tmp` growth (still 559 MiB used / 396 MiB available).
  Prior GP-07/GP-08/GP-09 edits remain intact.
- GP-10 remains open for product routing: the host still serves configuration from
  RAM-backed `config_store`/settings requiring explicit `persist_save`, the 3.4 MiB
  SD backing array remains, and there is no documented state directory, `--ephemeral`
  migration alias, or `start.sh`/`stop.sh` SIGKILL escalation. The manifest is
  immutable and unused by the live owners; an SD-aligned append backend and full
  product geometry/partition accounting are not claimed. No manifest authenticity,
  rollback or layout migration is provided.

## 2026-11-07 GP-09 Typed Configuration and Mutation Boundaries
### Requirements: FLS-T-003, FLS-T-009, WC-T-012

- Added `shared/data/config_service.{h,c}`, a single-threaded, caller-owned
  32-zone configuration authority over an exclusive byte-erasable journal region.
  The versioned little-endian payload is 121 bytes / 136 framed bytes. The typed
  effective record has stable identity, explicit physical/soil bindings, exclusive
  OFF/SCHEDULE/MOISTURE policy, dose basis/plant count, recurrence and finite
  runtime/volume/moisture limits. Per-zone and per-plant four-plant quantities are
  distinct, checked for overflow and never inferred from legacy ambiguous fields.
- Every create/update/delete requires the current global revision. Stale clients
  cannot publish, IDs are service-allocated rather than discovery-derived, and
  full-history high-water replay retains holes/tombstones without ID reuse.
  Semantic no-ops do not append, consume a revision or call scope preparation.
  Counter exhaustion and capacity are explicit errors, not wrap or truncation.
- Required capability validation and quiesce/disarm callbacks precede commit.
  Changed scope is prepared before append; verified sync/readback precedes RAM
  publication. Duplicate VC, overlapping whole-outlet/VC and incompatible
  same-outlet shapes are rejected. Recovery structurally checks all records and
  validates final live bindings, never historical obsolete hardware bindings.
  Recovered snapshots are unarmed; no arm/grant API is invented.
- Ambiguous media failures fence readiness but retain the prior readable snapshot.
  The journal deliberately fences non-erased torn tails; recovery does not hide
  them by selecting an older prefix. Fully synced-but-unacknowledged records may
  recover as newer unarmed state. The service does not implement rollback
  authentication, media provisioning, compaction, rollover or legacy migration.
  Caller-supplied recovery staging avoids a hidden multi-kilobyte local frame.
- Legacy watering/schedule/settings/zone POSTs now stage and validate complete
  candidates, reject recognized duplicates/narrowing/trailing content and reject
  unsupported `expected_revision` instead of pretending to honor it. Empty zone
  schedules remain no-ops; volume/no-op saves preserve monthly basis and unknown
  bindings do not create ghost zones. No-op settings/zones do not write records.
  Watering/schedule remain volatile and no global product CAS is claimed.
- Review found a settings retry could erase the last confirmed slot after metadata
  advanced on an unverified write. Settings/zones now latch `write_fenced` before
  writing and clear it only after successful verification. Sync/readback/commit
  ambiguity prevents a retry from erasing confirmed data; white-box tests inject
  faults without exposing production fault-control endpoints. GETs expose the
  fence. A legacy error is still ambiguous across reboot: a complete newer record
  may load, and RAM-backed stores require explicit file persistence.
- Simulator plan construction rejects unsupported multi-PC shapes, malformed/
  role-colliding serials and inventory truncation before enabling a partial plan.
  Commissioning/arming happens only after complete entry construction; invalid
  plans are disarmed and publish `config_unsupported`. Automatic/manual starts
  are refused while stop/abort and retained-owner cleanup remain available.
  Regression fixtures verify the default one-PC plan still works and unsupported
  shapes cannot silently enable the first PC or first 32 VCs.
- Strict object-close checks exposed a pre-existing reader error where empty
  nested containers lost the parent separator state. Fixed object/array close
  state and preserved parse errors; trailing commas in recognized scalar/nested
  configuration structures are rejected. This is not a complete audit of the
  permissive unknown-value skip path. A writer unit test now checks explicit
  payload length rather than reading an uninitialized terminator.
- Verification: full CTest passes 183/183 (69 unit, 8 integration, 102 scenario,
  4 RTOS entries), including three new test executables. The 13-case config service
  suite and 10-case JSON suite pass standalone strict-warning UBSan checks;
  service instrumentation covers new module/tests, not every linked library.
  Fault coverage includes all 136 framed torn-write positions and erase/write/
  sync/readback boundaries; CAS/sparse IDs/scope callbacks/binding/volume round
  trips, legacy unchanged GETs/no-op writes/fenced retries and topology refusal
  are covered. Host and cross-compiled firmware size gates pass; CCU stays at
  325620 text / 296980 BSS bytes, 43% configured RAM headroom. Host owner/staging
  sizes are 5216/5144 B; Cortex-M33 4688/4632 B. Local target recovery/upsert/
  commit frames measure 760/576/160 B, not total call-chain stack. No downloads,
  new build trees or target heap. `/tmp` remains 559 MiB used / 396 MiB available
  (59%); workspace scratch only. Prior GP-07/GP-08 edits remain intact.
- GP-09 remains open for wiring the owner into all HTTP/config/topology writers,
  authoritative field presence/provenance and schema migration, real validated
  capability/disarm adapters, target startup/worker placement, batch topology
  transactions, retired-ID/rearm policy, manifests/anti-rollback and physical
  qualification. Legacy routes are not made CAS-safe by the existence of this
  separate owner, and no stable IDs are fabricated for the live legacy model.

## 2026-11-06 GP-08 Bounded Moisture and Retained Restrictions
### Requirements: —

- Moisture configuration now requires an explicit finite sample-age bound and
  campaign volume/count bounds; warmup is explicit and may be zero for fixtures.
  Missing limits inhibit the policy instead of choosing a hardware default.
  Quality/unit/range/future-time checks preserve the source capture timestamp.
  A warmed-up sensor must provide an acquisition after warmup, and soak completion
  requires a post-soak acquisition rather than a still-age-valid cached reading.
  These are normalized 0..1000 soil inputs, not a new raw-sensor calibration map.
- Added campaign volume/count charges independent of the rolling daily bucket.
  Daily aging cannot replenish a dry/stuck campaign. Reaching a campaign limit
  latches a terminal state; increasing caps or changing the calendar does not
  restart it. Explicit rearm resets campaign counters but retains the daily debit.
  Wet target completion also latches; ordinary readings cannot silently rearm it.
- Added validated, bootstrap-only recovery evidence with independent daily and
  campaign counters, state, previous longer soak/warmup durations and sticky
  pending-limit evidence. Unknown downtime is not credited: recovery rebases full
  waits/aging conservatively. Restore cannot replace a live campaign with zero
  evidence. Long soaks may retain campaign charges after the daily bucket ages;
  rearmed campaigns may retain daily charges with zero current-campaign debit.
  This API is not a persisted product encoding or an independent journal.
- Parameter edits retain reservations, target/limit/inhibited latches and the
  longer active wait. Lowering then raising a cap cannot clear a pending limit.
  Loop owner ports expose snapshots, supported parameter edits and explicit rearm;
  admitted correlated work blocks disruptive edits/rearm. A separate soil source
  serial is mandatory for moisture entries instead of implicitly using the
  watering VC or another zone's sample. Existing adapters support one soil channel
  per VC; product channel/capability/identity commissioning remains open.
- Simulator configuration changes no longer replace an active/queued owner or
  any existing moisture policy context. They publish `config_pending`, suspend
  new automatic admission, and retain feedback/STOP/isolation and pending tracking.
  Reverting the effective fingerprint does not reset policy evidence. Disruptive
  topology edits are refused while the owner must be retained. Effective timeout
  configuration changes only with an accepted owner. The legacy 64-bit fingerprint
  is not a collision-proof revision/arming contract; explicit whole-world reset
  remains a simulation reset, not durable product recovery.
- Simulated soil telemetry now validates response source and retains actual local
  simulator capture time. Cache reads and scenario callbacks no longer create
  freshness. Fixtures provide explicit profile bounds, soil bindings and new
  post-dose samples. SC018 still exercises the daily cap independently of a
  separate larger campaign bound; SC067 supplies complete explicit recovery
  evidence rather than assuming downtime completed a soak.
- Independent review caught live-restore reset, valid long-soak recovery, loss of
  terminal observation on invalid time, and pre-soak cached-reading reuse. All
  were addressed with regressions. A matching terminal observation is retained
  through backward/sentinel time and starts the hold/soak rebase only at the next
  valid owner instant; unrelated operation results cannot release it.
  Integration fixtures now make configuration idle before resetting the simulator
  world, rather than relying on topology edits to erase another test's live work.
- Verification: final full CTest run passes 180/180 (66 unit, 8 integration,
  102 scenario, 4 RTOS entries); the 26-case moisture suite also passes standalone
  `-Wall -Wextra -Werror` with UBSan. Host and firmware builds/size gates pass.
  CCU text/BSS is 325620/296980 B (+576/+4320 B from GP-07), 43% configured RAM
  headroom; measured host/target runtime sizes are 21256/20560 B. No downloads or
  new build trees. Workspace scratch/probes only; `/tmp` remains 559 MiB used /
  396 MiB available (59%). `git diff --check` passes. Prior GP-07 edits preserved.
- GP-08 remains open for atomic durable coupling of policy/hold/soak/debits and
  rearm to ADMIT/results, stable configuration identities and product restore,
  authoritative edit/recovery ownership, physical sensor binding/calibration and
  response qualification, and a separately enabled capped fallback policy.
  No fallback is enabled by this increment and no physical safety limit is claimed.

## 2026-11-06 GP-07 Shared Recurrence and Window Capacity
### Requirements: —

- Added read-only `irr_scheduler_next` and routed execution's `irr_scheduler_due`
  through the same eligibility implementation. Preview respects claimed/missed
  frontiers, deferred claims and incomplete bounded scans without changing state
  or failure outputs. Direct recurrence arithmetic supports daily, weekly, sparse
  N-day anchors, clamped monthly days, leap years, overnight and multi-day windows.
  Extreme epoch/close overflow fails closed; monthly math does not narrow years.
- Added shared selected-rule validation for preview, matching, catch-up and entry
  installation. Invalid time/window/mask/monthday/N-day anchor configurations do
  not install or accrue phantom misses. N-day anchors explicitly refer to civil
  days: no occurrence is eligible before the nonnegative anchor day.
- Added `WateringLoop::nextScheduledOccurrence` over the actual execution
  scheduler state. It uses an ephemeral entry index, not a new stable schedule
  identity, and does not grant arming/admission permission. Moisture-gated doses
  are not represented as automatic schedule claims.
- Reproduced insufficient-window admission before the fix: a ten-second deadline
  fit the window but its full PC-stop/VC-isolation envelope did not (58 coordinator
  cases, 1 failure). Finite-window requests now reserve the existing cleanup
  envelope after hard expiry and one full initial permit before it. Admission
  includes conservative active/queued predecessor release bounds, rejects
  arithmetic overflow, and runs before operation-ID allocation/durable ADMIT.
  Unwindowed manual behavior is unchanged.
- Revalidate capacity before VC opening, while awaiting its acknowledgment and
  before PC start. Whole-second civil samples reserve unknown fractional phase;
  a forward correction with too little time remaining closes a prepared VC rather
  than starting the PC. Active monotonic STOP/isolation logic is not replaced by
  calendar time. This is a necessary time-envelope check, not a calibrated
  requested-volume or physical flow/prime/coast completion guarantee.
- Tests cover preview/execution equivalence, claim-aware nonmutation, monthly
  29/30/31 and leap clamps, N-day interval 65535, long/overnight windows, malformed
  rules and integer extremes. Coordinator/loop regressions cover exact capacity,
  active and queued predecessors, VC-less isolation, no ADMIT/ID/claim/hold on
  rejection, and civil/monotonic pre-dispatch revalidation. Updated older tests
  that deliberately admitted impossible windows. The simulator bridge now expects
  only the feasible first claim rather than claiming five destinations up front;
  the remaining occurrences remain eligible for later ticks.
- Verification: final full CTest run passes 180/180 (66 unit, 8 integration,
  102 scenario, 4 RTOS entries). All 29 scheduler cases also pass a standalone
  `-Wall -Wextra -Werror` undefined-behavior-sanitized build. Host build and all
  firmware size gates pass: CCU text/BSS 325044/292660 B (+588/+0 B), 44% configured
  RAM headroom, no new heap/state/layout requirements. Independent diff/call-path
  review reported no concrete introduced findings. `git diff --check` passes;
  workspace temporary storage used, no downloads/new build trees, `/tmp` remains
  559 MiB used / 396 MiB available (59%).
- GP-07 remains open. Existing durable ADMIT records retain civil windows but
  lack authoritative stable schedule/occurrence IDs and a full-history claim/scan
  projection; retained result slots can be evicted. RAM claims after ADMIT cannot
  by themselves close the crash gap. Stable configuration identity/edit semantics
  must precede atomic production claim/watermark recovery; no IDs are fabricated
  from destination/serial/revision or a new media partition. Product service/UI
  preview binding, restart/property evidence and commissioned flow/prime/coast/
  latency feasibility remain outstanding. The existing cold-run guard is retained.

## 2026-11-06 GP-06 Clock Evidence and Durable Context
### Requirements: FLS-T-010, SYS-T-016

- Added a non-wrapping change generation for accepted UTC samples, actual fixed
  offset/limit edits and reset reports. Identical configuration is idempotent;
  rejected edits leave the authority unchanged. Generation exhaustion cannot
  authorize scheduling or prevent reset invalidation. Unknown reset reasons are
  normalized, and reset clears the old monotonic anchor.
- Reproduced a stale-sample defect before the fix: an older monotonic sync sample
  replaced a newer one (20 clock tests, 1 failure). Backdated monotonic evidence
  is now rejected within one boot, while forward/backward civil corrections and
  new monotonic anchors after reset remain supported.
- Added owner-thread clock snapshots containing derived UTC/local time, source,
  holdover/error, generation and boot/reset context. Invalid calendars are not
  substituted with last-known wall time. Expiry is observable without inventing
  a time-change event or mutating the authority. Added C reset/status/store ports;
  the bridge validates source and monotonic domains before narrowing values.
- Added `shared/data/clock_store.{h,c}` using existing journal sync/readback and
  corruption fences. The explicit versioned little-endian payload is 76 bytes,
  91 with framing; no raw struct serialization. Recovery validates the complete
  ordered history, never silently substitutes an older malformed-latest record,
  and restores boot/config/error/generation context with UTC/source invalidated.
  The region is borrowed, stable, exclusively owned and byte-erasable. Linear
  full/corrupt/unavailable storage does not trigger formatting or evidence erasure.
- `CcuRuntime` can attach this separate region once before clock edits/live work.
  Attached clock edits commit before publication. Persistence failures, including
  full storage, disable calendar evaluation without disabling active monotonic
  STOP/isolation. Reset invalidation is immediate even if its checkpoint fails.
  Failed initial attachment cannot fall back to volatile calendar authority.
  Same-media clock/operation overlap is rejected in either attachment order; a failed idle
  operation reconfiguration also revokes the prior run without modifying media.
  The overlap re-verification case was found in an independent review and covered
  by a regression. Distinct wrapper aliases remain a caller layout invariant.
- Tests cover consistent/invalid/expired snapshots, generation idempotency and
  exhaustion, stale evidence, forward/backward corrections within a scheduled
  window without extending deadlines, cold restart invalidity, persisted restart
  context, failed reset/update, full storage and STOP after persistence failure.
  Store tests cover all 91 torn-write positions, malformed shape/version/kind,
  sequence/generation order, CRC, media errors and geometry. A paged-file close/
  reopen test confirms synced context survives while current time does not.
  That fixture now honors `TMPDIR` and cleans its files/directory.
- Verification: full host build and cross-compiled firmware gates pass; final
  CTest run passes 180/180 (66 unit, 8 integration, 102 scenario, 4 RTOS entries).
  Native/Cortex-M33 probes measure clock authority 88/88 B, snapshot 88/80 B,
  store 64/56 B and runtime 16928/16240 B. CCU text/BSS is 323980/292660 B,
  retaining 44% configured RAM headroom. No heap, downloads or new build trees
  were added. Builds used workspace temporary storage; `/tmp` remained at
  559 MiB used / 396 MiB free (59%). `git diff --check` passes.
- GP-06 remains open: product startup has no real RTC/NTP/reset binding, qualified
  region allocation or asynchronous/bounded checkpoint I/O. The host simulator
  still bypasses this owner in places and the WC host model still has independent
  uptime/fabricated-validity paths. Service/history publication, authenticated
  rollback/high-water protection, rollover/recovery, stack/STOP latency and
  physical clock/error qualification are not claimed by these portable ports.

## 2026-11-06 GP-05 Asset and UI Boundaries
### Requirements: COM-T-012, UI-T-003, UI-T-004

- Extended loopback static-serving tests to read every local script/stylesheet
  reference from both UI entry pages and compare complete response bodies against
  the source and generated dist files. Dist files are checked in both plain and
  gzip modes, including Content-Length, Content-Type and Content-Encoding. Source
  gzip fallback and the existing large-i18n/traversal checks remain covered.
- Reproduced gzip negotiation failure before the fix: `gzip;q=0` incorrectly
  selected compressed content. Negotiation now matches whole, case-insensitive
  coding tokens and validates bounded qvalues, explicit refusals and wildcard
  fallback. An explicit gzip refusal overrides the wildcard. Conflicting duplicate
  gzip entries cannot override a refusal.
- Replaced detached fixed-port test listeners/startup sleeps with joined,
  ephemeral-port one-request servers and socket timeouts. Added both UI trees to
  test dist generation and all HTML/CSS/JS source dependencies so script edits
  invalidate the test dist rather than testing stale output.
- UI edits omit an untouched WiFi passphrase, expose explicit clearing, reject
  simultaneous replacement/clear, and validate blank, fractional, nonfinite and
  out-of-range settings/zone values before mutation callbacks. Retained the existing
  monthly schedule basis. These checks are API/UI bounds, not commissioned limits.
  The working tree already contained the service-side omission-preserves-secret
  behavior; this increment does not introduce another credential owner.
- Verification: the expanded asset executable failed before negotiation changes
  (8 passing cases, 1 failure), then passed all 9 cases. Rebuilt targeted host
  executables; CTest passed `test_http`, `test_wc_api` and `test_webui_serve` (3/3).
  Node syntax checks passed for all six changed/new UI scripts/configs, and
  Playwright discovery found four isolated UI boundary tests. Browser execution
  remains unverified because no Chromium runtime is installed. No full-suite,
  sanitizer or physical qualification is claimed.
- Two later immediate post-build runs reported zero-filled expected-file bytes
  versus normal served bytes in different generated files. Subsequent inspection
  showed normal bytes, and five reruns without generation passed. Changed
  `tools/minify.py` to publish each asset using a same-directory temporary file,
  flush/fsync and atomic rename rather than in-place truncation. After that
  change, three repeated runs of all three focused CTest executables passed,
  followed by another fresh normal build and immediately passing asset run.
  Added expected-file gzip magic checks for clearer diagnostics. No retry masks
  failures. This evidence supports the publication fix, but does not establish
  the exact filesystem-level cause or qualify arbitrary concurrent readers/builds.
- Resource correction following user feedback: delegated test setup placed Node
  tooling and a Chromium download in the 955 MiB `/tmp` tmpfs. Stopped the download,
  relocated task-created payloads into ignored `build/tool-cache`, verified copied
  tooling before removing temporary copies, and restored free space from about
  70 MiB to 396 MiB (93% to 59% used). Existing ARM
  tooling/unrelated files were preserved. The workspace mount does not support
  the tooling symlinks or Make jobserver FIFOs; subsequent checks used explicit
  Node entry points, workspace
  `TMPDIR=build/tmp` and Make's pipe jobserver. No further downloads were made.
- Repeated API runs exposed another resource leak in the existing credential
  persistence helper: it hardcoded `/tmp` and removed the config fixture but not
  its 3.3 MiB SD companion. The helper now honors `TMPDIR` and cleans both files
  before checking persistence/read assertions. Removed the 24 companions produced
  during this session. The latest focused 3/3 run left `/tmp` unchanged at 559 MiB
  used / 396 MiB available. One intervening API run failed its existing socket
  `415 Unsupported Media Type` assertion while the credential case passed; a
  subsequent complete focused run passed. That intermittent rejection-response
  failure remains unqualified rather than being reported as a stable suite pass.
- GP-05 remains open for complete boundary/service coverage and execution of the
  new browser cases. The rest of the modernization program, including hardware
  commissioning and qualification, is not completed by this increment.

## 2026-11-06 Remaining-Work Tracking Cleanup

- Replaced the completion-audit matrix and repeated increment reports in
  `plans/gpt_remaining.md` with a remaining-work-only checklist grouped by area.
  Removed completed-feature evidence, historical task counts, duplicate execution
  summaries and build/sanitizer history from that file, reducing it from 371 to
  132 lines.
- Retained GP identifiers only for their still-open substeps and acceptance work;
  an entry no longer implies that none of that task has been implemented. In
  particular, existing identity checking, CCU run-guard publication/revocation,
  bounded recovery attempts, HTTP containment and monotonic moisture logic are
  not listed again as work to implement.
- The latest verified run-guard implementation and test/resource results are
  recorded in the next entry. Complete checkpoint/clean-close/audited re-enable,
  real authority loading, rollback protection, ledger/service integration and
  hardware qualification remain open rather than being silently declared done.
- This update changes tracking documentation only. No implementation files,
  test expectations, original plan requirements, commits or pushes were changed.
  Checked coverage of all 40 GP identifiers and passed `git diff --check`; no
  application tests were rerun for this documentation-only change.

## 2026-11-06 GP-11 Boot Run Guard and Suspension
### Requirements: FLS-T-005, FLS-T-010

- Reproduced two missing barriers before implementation: a cold owner after a
  fully completed operation regained admission, and empty ABORT_ALL allowed a
  later request. Added a durable BOOT_RUN_GUARD before ordinary CCU admission,
  including manual work, and immediate RAM revocation on operator abort. The
  already-open guard preserves cold suspension without a new abort-time guard
  write. Existing cancellation I/O/worker latency still needs qualification.
- First-run claim is explicit, not startup recovery. It is allowed only on a
  matching provisioned identity-only journal, after sync/readback; it does not
  bypass hardware/boot checks. Guard payload/framed size is 17/32 bytes; guard
  sequence and operation IDs are distinct. Recovered guards never become owned
  merely by replay, PASS, reconfiguration or a matching media-object address.
- Added derived RUN_GUARD check 6 and C bridge begin/suspended ports. Readable
  storage and known terminal outcomes are not control authority. Safety finish,
  queued cancellation and retained-target STOP/CLOSE remain available while
  suspended. No water is credited by a guard or recovery command.
- Store recovery preserves explicit preclaim revocation. Direct coordinator
  ABORT_ALL revokes too; internal boot/safety quiescence is separate so initial
  unavailable services do not poison clean commissioning. Initial platform reset
  reports on an unclaimed factory asset remain usable; resets after a claim or
  existing open guard suspend it.
- Independent review found unsafe live-token restoration through mutable media
  objects and failed verification. Removed that restoration entirely. Any idle
  re-verification after a claim restores readable facts only, not authority,
  even for identical handles or repaired I/O. Tests cover same pointer with new
  backing, backend context, size and read/sync failures. Busy rejection remains
  non-destructive to current safety work.
- Added strict guard version/order/sequence/time checks, 35 publication fault
  cases (32 byte cuts, erase, sync, readback), abort with failed persistence,
  preclaim abort/recovery, successful-but-unclean restart, C bridge gates and file
  close/reopen. File closure alone is not a clean essential-state checkpoint.
  Synthetic fixture authorization/reset is explicit, never a product recovery
  endpoint or an invented site enable/identity.
- Verification: full host/firmware build and CTest pass 179/179 (65 unit /
  8 integration / 4 RTOS / 102 scenario). Fully instrumented C ASan+UBSan passes
  45 store / 12 file-media cases; instrumented C++ runtime / coordinator / loop
  sources pass 58 / 57 / 15 cases with prebuilt C dependencies. This is not a
  full-project sanitizer or hardware qualification run. All four image gates pass.
  CCU is 323,956 B text (+192 B) / 292,588 B BSS (+16 B), with 44% configured
  RAM headroom. Native store is 1768/1696 B, runtime 16848/16168 B
  (host/Cortex-M0+). No heap allocation was added.
- Remaining: complete checkpoint, clean-close and audited re-enable, actual
  ledger/claim durability, other-authority/standalone guards, real external
  authority loader, rollback/high-water, async storage/transport and UI policy.
  No close/resume endpoint is provided without that evidence. Physical timing,
  stack and isolation remain unqualified. No GP task is fully closed or committed.

## 2026-11-05 GP-11 Provisioned Journal Identity
### Requirements: FLS-T-005, FLS-T-010

- Added a mandatory product-runtime identity boundary: an expected opaque 16-byte
  identifier must be supplied from trusted durable authority outside the journal.
  There is no default or extraction from replaceable journal bytes. The matching
  IDENTITY marker must be first (17 payload / 32 framed bytes), or startup remains
  unavailable. Erased, foreign and unprovisioned media cannot become fresh ready
  state merely through ordinary configuration/recovery.
- Added explicit `provision_empty` for an entirely erased, independently authorized
  fresh/quiescent region. It scans without destroying existing evidence, refuses
  populated/torn regions and never migrates or clears faults. Generic journal
  append can prepare bytes already verified blank. Sync/readback ambiguity may
  have persisted the marker: verification, not reformat, determines the result.
  No production endpoint or startup path automatically provisions missing data.
- Required-mode scan rejects malformed/versioned/duplicate/late markers and wrong
  identities before admitting work. Generic bare store recovery remains for offline
  diagnostic/codec compatibility, not product ownership. The marker does not
  consume an operation ID; v2 admissions/v3 terminals remain otherwise unchanged.
- Independent review identified and closed a legal API bypass: coordinator store
  attachment is now permanent and cannot switch the runtime into volatile/bare
  mode. CcuRuntime and WateringCoordinator copy/move are deleted to keep borrowed
  references and ownership stable. Invalid C-bridge attachment timestamps now
  follow the existing idle fence, while busy rejection preserves owned work.
- Added identity/loss/provisioning regressions, including marker shape/order,
  foreign and erased media, bounded C spans, identity replacement, subregion
  overflow/bounds and unchanged evidence. Thirty-four provision fault combinations
  cover 32 byte tear points, second-sync failure and readback failure. File tests
  verify independent identity across close/reopen and simulated external erasure.
  Fixtures explicitly provision a separate synthetic authority; this is not an
  installed hardware identity, entropy source, factory reset or recovery-clear.
- Verification: full host/firmware build and CTest pass 179/179 (65 unit /
  8 integration / 4 RTOS / 102 scenario). Fully instrumented C ASan+UBSan passes
  39 store / 11 file-media cases. Instrumented C++ runtime / coordinator sources
  pass 50 / 57 cases with prebuilt C dependencies; not full-project sanitizers.
  All four image/resource gates pass. CCU is 323,764 B text (+216 B) /
  292,572 B BSS (+40 B), with 44% configured RAM headroom. Native store is
  1752 B host / 1680 B Cortex-M0+; CcuRuntime 16832/16152 B. No new heap allocation.
- Still open: actual independently durable authority provisioning/loading,
  monotonic high-water and same-identity rollback/cloning protection,
  BOOT_RUN_GUARD, non-destructive legacy migration, real geometry/stack/timing
  qualification and actual ledger/owner integration. Identifier matching is not
  cryptographic authentication or physical recovery proof. No site value or
  hardware measurement was invented; no GP task is fully qualified or committed.

## 2026-11-05 GP-11/GP-18 Active Boot Safety Attempts
### Requirements: FLS-T-005, FLS-T-010

- Reproduced the missing recovery action before production edits: a retained
  interrupted operation kept readiness false but returned no PC STOP. Boot now
  snapshots known immutable targets before classification writes and schedules
  safety attempts even if those writes fail. Per-entry unresolved-terminal
  projection also captures v3 marked FAILED/CANCELLED records after replay.
- Added bounded recovery state for at most eight retained targets. STOP intents
  to routable PCs precede valve waits; CLOSE follows terminal evidence or the
  existing software stop timeout. Route availability and acknowledgement waits
  are bounded. Missing/retired/wrong-role/colliding nodes do not create guessed
  addresses. Missing PC routing still permits CLOSE to a known VC; missing VC
  routing exhausts an attempt without clearing recovery-required.
- Late routes do not restart expired waits. Safety commands may still be emitted
  at the boundary, but no fresh full wait is granted. Existing prototype stop /
  close bounds are reused; no hardware or site timing was fabricated. Invalid
  recovery timestamps are held at the prior valid recovery instant, and finite
  clock-horizon exhaustion never creates a new permit.
- Added command context independent of the empty post-reboot live queue. The C
  bridge serializes original operation IDs/outlets with zero new permission,
  never operation zero from the empty coordinator. Permit arithmetic is checked.
  Reconfiguration is rejected while live, queued or recovery work is pending,
  preserving the old journal and safety context instead of replacing them.
- Added owner-thread recovery status events for every pending target. Replies for
  an earlier STOP are not lost after a later STOP changes the command context.
  Identity-less live Feedback cannot act as recovery acknowledgement.
  Target VC messages use this port. Target PC status remains deliberately disabled
  until transaction arbitration/freshness qualification; this increment does not
  bypass that gate or treat unsolicited PC messages as proof.
- Independent review drove fixes for unroutable-node hangs, missing-PC suppression
  of known VC closure, multi-target reply correlation and late-route wait resets.
  Tests cover unarmed/missing/retired/wrong-role/colliding inventory, exact timeout
  boundaries, late discovery, classification write and second-sync failure,
  VC-less targets, two-target C-bridge IDs/events, marked terminals, legacy binding
  refusal, busy reconfiguration and the finite clock horizon.
- Verification: complete host/firmware build and CTest pass 179/179 (65 unit /
  8 integration / 4 RTOS / 102 scenario). Instrumented C++ runtime/boot sources
  pass 47 ASan+UBSan cases with prebuilt C dependencies; fully instrumented C
  operation-store cases pass 33/33. No full-project sanitizer or new browser run.
  All four configured firmware/resource gates pass. CCU is 323,548 B text
  (+1,568 B) / 292,532 B BSS (+568 B), retaining 44% configured RAM headroom.
  Native CcuRuntime is 16792 B host / 16112 B Cortex-M0+; store remains
  1736/1664 B. No new heap allocation or journal-format change.
- These are bounded command intents, not confirmed physical recovery. No water
  is credited and no fault latch is cleared, including after ACK or timeout.
  Old unbound/evicted targets, independent lost-media identity, BOOT_RUN_GUARD,
  async storage/send completion, actual hardware/session/ACK freshness and full
  ledger reconciliation remain open. Physical measurements and target readiness
  are not fabricated. No GP task is fully qualified; no commit/push was made.

## 2026-11-05 GP-11/GP-18/GP-21 Persistent Recovery Increment
### Requirements: FLS-T-005, FLS-T-010, WC-T-013

- Added full-journal uncertainty inhibition, completing the pending work after
  durable binding. Recording an UNCERTAIN terminal or rebooting again no longer
  grants admission. Readable storage is separate from actuation readiness; the
  derived RECOVERY boot check 5 cannot be cleared by a reported PASS. Safety
  results/history remain available while admission and repeat intents are blocked.
- Terminal v3 persists a store-derived unclean-recovery bit. FAILED/CANCELLED
  records after a recovered dispatch cannot substitute for audited recovery.
  Older v1/v2 history is retained conservatively. Terminal payload/framed size
  is 45/60 bytes; complete ADMIT/intent/result transactions use 203 bytes.
- Queue cancellation now runs on unready idle steps as well as active steps.
  PC stop and VC isolation remain live, including cancellation-write failure.
  Returning readiness does not revive cancelled work. Initial missing media does
  not permanently inhibit later clean commissioning.
- Preserved measured operation-scoped cancellation without globally poisoning
  unrelated work. Late STOP cannot reclassify an already ambiguous terminal;
  intermediate readings remain lower bounds with unknown tail rather than final
  totals. SUCCESS requires valid terminal target-volume evidence. A confirmed
  VC-less stop reports electrical evidence only, never hydraulic qualification.
- Expanded review-driven regression coverage: v3 marked FAILED/CANCELLED survives
  result eviction just like UNCERTAIN; v1/v2 histories are tested too. Each is
  replayed twice after eviction. Added 124 marked/unmarked terminal failure
  combinations (60 tear cuts, sync failure and readback failure each); failed
  writes cannot publish a result, and replay retains evidence or fails closed.
- Validation: complete host/firmware build and CTest pass 179/179 (65 unit,
  8 integration, 4 RTOS, 102 scenario). Fully instrumented C ASan+UBSan passes
  33 operation-store cases and 10 file-media cases. Instrumented C++ coordinator
  and runtime pass 56/37 cases with prebuilt C dependencies; not a full-project
  sanitizer run. CCU is 321,980 B text / 291,964 B BSS, with configured gates
  passing. No new heap allocation; target stack/media timing is not qualified.
- Important open findings from independent review: an erased/substituted journal
  is still indistinguishable from fresh empty storage without an independent
  provisioned identity; current boot reconciliation records uncertainty but does
  not actively STOP/CLOSE remote targets. Both remain explicit release blockers,
  along with boot guard, actual ledger settlement, audited recovery-clear,
  latch-aware compaction and full service/owner integration. No media erase is
  authorized as recovery. Target hardware remains unavailable/unarmed where
  required evidence is missing. No full GP-task closure, commit or push is claimed.

## 2026-11-05 GP-09/GP-11/GP-18 Durable Binding Increment
### Requirements: FLS-T-003, FLS-T-005, FLS-T-009, FLS-T-010, WC-T-012

- Added explicit commissioned stable-zone bindings to the coordinator: zone ID,
  destination, PC serial, optional VC serial and physical outlet. Discovery and
  arming alone do not authorize a durable operation. Bindings are immutable
  (identical publication is idempotent); replacements preserve the zone ID while
  retiring old devices. Old identities cannot be re-armed, rebound or made live
  by reconnect/lease/ack metadata. Invalid zero device/replacement identities are
  rejected, preventing accidental VC-to-VC-less conversion.
- Durable enqueue validates the caller tuple against this commissioned map and
  current roles/arming/reachability, snapshots the stable zone rather than
  deriving it from a destination index, and freezes the physical tuple. Dispatch
  revalidates it; queued work is not redirected to replacement hardware. The map
  is RAM-only and still needs the GP-09 durable effective-config owner. Target
  discovery does not fabricate these bindings or commissioning measurements.
- Added `irr_operation_admission_t` and explicit schema v2 ADMIT encoding: 95-byte
  payload / 110-byte framed record, including immutable targets, reservation
  evidence and local-civil eligibility bounds alongside the original request
  and accepted monotonic instant. Sync/readback remains the publication barrier.
  Positive reservation evidence must cover the request and cannot be UNKNOWN.
  Runtime currently records zero because no shared budget authority is connected;
  codec tests with positive evidence do not prove tank admission.
- Reproduced the inclusive-close admission defect before the fix. New admission
  and first intent use half-open monotonic windows and expiry checks. Policy
  enqueues now retain their window rather than replacing it with NEVER. Latest
  civil eligibility is revalidated before VC/PC start as well: forward/backward
  corrections or lost clock authority cannot bypass the original monotonic bound.
  Whole-second input trims one second conservatively; it does not invent a
  subsecond phase. Already-delivering work retains bounded stop/isolation paths.
- Preserved actual v1 writer semantics in recovery, including admission at close
  and old intents written after expiry. Such history cannot redispatch and has
  unknown binding/zero reservation evidence, not inferred targets. V1 histories
  can receive v2 recovery terminals; v1 intent cannot downgrade a v2 admission.
  Mixed-history golden fixtures and CRC-valid malformed metadata are covered.
- Hardened unknown/zero requested-volume and negative-time shape checks, removed
  target short-enum comparison warnings, rejected permit/margin overflow and used
  checked absolute lease expiry for initial open/renew. A lease that cannot be
  represented finitely cannot authorize a new actuator command.
- Independent reviews drove fixes for caller-trusted targets/index-derived IDs,
  discarded schedule windows, logical retirement, historical v1 rules, schema
  downgrade and clock/lease arithmetic. Tests cover exact binding snapshots,
  stable IDs beyond JavaScript's safe integer, replacement without retargeting,
  queued/partly prepared expiry, civil corrections, logical retired identities,
  file close/reopen, ambiguous sync and every torn-ADMIT cut point (0..109).
- Verification: full host/firmware build and CTest pass 179/179 (65 unit /
  8 integration / 4 RTOS / 102 scenario). Standalone fully instrumented C
  ASan+UBSan passes 27 operation-store and 10 file-media cases. Instrumented C++
  coordinator / loop / runtime sources pass 52 / 15 / 34 cases with prebuilt C
  dependencies; not a full-project sanitizer run. All configured target gates
  pass. CCU is 321,620 B text (+2,168 B from prior increment), 291,964 B BSS
  (+1,328 B), retaining 44% configured RAM headroom. Compiler probes: admission
  context 96 B; zone binding 24 B; operation store 1736 B host / 1664 B Cortex-M0+;
  CcuRuntime 16224 B host / 15544 B Cortex-M0+. No heap was added to these cores.
- Remaining gates: actual atomic ledger reservation/settlement, occurrence/client
  idempotency keys, durable config/CAS publication, persistent terminal-uncertain
  inhibition and explicit audited recovery, boot guard/compaction, async target
  media, on-wire retirement/session authority and physical qualification. The C
  admission/entry ABI changed; all in-tree consumers were rebuilt, but no external
  binary compatibility is claimed. No commit/push or full GP-task closure.

## 2026-11-05 GP-08 Exclusive Policy and Monotonic Moisture
### Requirements: —

- Reproduced three failures before editing production code: wet moisture-mode
  zones admitted a scheduled dose, a one-second monotonic tick plus civil-day
  jump admitted a second dose during soak, and civil rollover reset reserved
  water. Regressions now pass. Per-entry moisture mode is exclusive; its optional
  schedule only gates eligibility, using the scheduler's full multi-day window
  predicate rather than a separate today/yesterday approximation.
- Removed civil epoch/day input from `shared/control/moisture.*`. Soak uses
  local monotonic microseconds. A fixed-size conservative cap bucket retains all
  charges until 24h after the latest dose, so civil changes cannot replenish it.
  This may over-retain water relative to exact rolling debits. It is policy
  state, not the GP-12 shared tank ledger or measured delivery attribution.
- Invalid configs/restore evidence inhibit admission. Scale/range and future
  sensor timestamps are rejected; channel freshness still requires commissioned
  producer/binding limits. Recording rejects duplicate-in-soak, over-cap/oversize,
  zero-volume, counter-wrap and invalid-time mutations. Aggregate restore retains
  charges and rebases soak/24h aging to this boot instant; unknown downtime never
  earns permission. Impossible retained count/volume combinations are rejected.
- Added optional admitted-ID output to coordinator enqueue; failed admission
  clears it. Loop pending state stores that exact ID, not destination/trigger.
  Admitted moisture work defers soak and cap aging while queued/active. Matching
  Done releases pending only after a valid monotonic hold. Soak therefore starts
  conservatively at terminal observation, not while work waits in the queue.
  Missing/cancelled/aborted completion evidence remains held pending recovery.
  CcuRuntime tracks pending even when clock authority/boot readiness is lost,
  before paths that advance safety work without evaluating calendar policy.
- Independent review identified and corrected destination-only completion
  matching, ignored failed holds, bypassed tracking under unavailable authority,
  impossible aggregate restores and truncated multi-day eligibility. Removed
  unused initialization flags to accommodate the operation ID without new heap
  state. Entry members are now value-initialized; delivery deadline addition uses
  the existing saturating monotonic helper.
- Updated scenario/core/runtime callers and removed obsolete civil-day/soak
  restore keys. SC017/SC018 now explicitly use zero-soak *component* fixtures for
  target/cap transitions; they do not claim physical soak qualification. SC067
  now expects civil-clock advancement not to complete a restored soak. Nonzero
  soak boundaries, terminal-relative waiting, queued cancellation, unrelated
  Done, invalid completion time and long windows have dedicated unit harnesses.
- Verification: full host/firmware build and CTest pass 179/179 (65 unit /
  8 integration / 4 RTOS / 102 scenario). Moisture core passes 14/14 under
  standalone ASan+UBSan. Instrumented C++ loop/coordinator passes 13/13 and
  runtime/boot passes 34/34, linked with prebuilt C dependencies; this is not a
  full-project sanitizer build. All configured firmware/resource gates pass.
  CCU text is 319,452 B (+600 B), BSS unchanged at 290,636 B; compiler probes show
  80 B per moisture context on host/Cortex-M0+. Nested-make jobserver warnings
  remain; the intermediate short-enum comparison warning was corrected.
- Still open: atomic durable admission/soak/hold records, actual tank settlement,
  campaign rearm/limits, calibrated fresh sensor binding/nonresponse logic,
  operator recovery and effective config owner. Host fingerprint reconstruction
  still discards RAM contexts, so restart/edit safety and GP-08 acceptance are
  not complete. Hardware/timing commissioning remains unqualified. No commit or
  push was made.

## 2026-11-05 GP-05 HTTP Boundary and SSE Increment
### Requirements: COM-T-012, UI-T-003, UI-T-004

- Added red-before/green-after regressions for foreign-origin mutation, ambiguous
  body framing and browser-simple POST: all three originally reached a mutation
  handler and returned 200. They now fail before routing. This is GP-05 /
  GR-31 / GR-37 / GR-39 containment, not completion of GP-26 security.
- `shared/net/http.{h,c}` now rejects foreign/null/scheme-mismatched Origin and
  cross-site fetch metadata on POST/OPTIONS. Current adapters are plaintext HTTP;
  HTTPS is not treated as the same origin. Origin-less JSON/binary clients and
  shipped bodyless cancel/activate/scenario commands remain supported. Nonempty
  bodies require JSON or octet-stream; simple browser media types are refused.
  Wildcard CORS was removed; `testui/js/api.js` now uses relative URLs, as webui
  already did. README/API contract describe same-listener serving instead of
  direct `file://` access.
- Request parsing rejects truncated method/path/query values, malformed request
  lines, embedded header controls, duplicate framing/security headers, numeric
  Content-Length overflow/junk and unsupported request Transfer-Encoding. Header
  work is bounded to 32 headers / 8192 aggregate header bytes, separately from
  the existing 1024-byte line and 4096-byte body limits. No transport timeout or
  nonblocking owner-loop claim is made.
- SSE now accepts explicit bounded event/data spans, rejects NUL/event-line
  injection/oversize before writing, prefixes multiline data, reports stream
  failure and emits correct hexadecimal HTTP chunk lengths. The previous sender
  used decimal chunk lengths and could silently omit large data. No 1024-byte
  SSE staging array or strlen requirement remains. Product `handle_events` checks
  JSON writer overflow before headers and passes its exact length.
- `tests/unit/test_http.c`: 21 passing cases, including actual chunk decoding,
  non-NUL spans, 4096-byte data, framing limits and partial-chunk failure budgets.
  `tests/integration/test_wc_api.c` verifies a foreign JSON POST over a socket
  returns 403 without changing control state; invalid body media returns 415.
  Existing bodyless-command integration regressions remain green. Review caught
  and corrected initial scheme comparison and bodyless-client compatibility gaps.
- Verification: `cmake --build build/host -j 2` and complete CTest pass 179/179
  (65 unit / 8 integration / 4 RTOS / 102 scenario); standalone HTTP ASan+UBSan
  passes 21/21. All four firmware build/resource gates pass, CCU unchanged at
  318,852 B text / 290,636 B BSS. HTTP route handlers remain host-only. Compiler
  probes measure request context at 5416 B host / 5408 B Cortex-M0+, an increase
  of 784 B; target HTTP storage/stack allocation is not qualified. Nested-make
  jobserver warnings remain; full-project sanitizer/browser runs are not claimed.
- Changed API contracts and FILE-INDEX accordingly. Remaining GP-05 work includes
  complete asset and numeric/credential/browser validation. GP-26 still needs
  trusted-Host/rebinding policy, session tokens, bounded nonblocking I/O,
  timeout/backpressure and SSE sequence/backlog handling. No hardware readiness,
  full task completion, commit or push is claimed.

## 2026-11-05 Plan Recheck and GP-12 Budget Foundation
### Requirements: —

- Rechecked `plans/gpt_plan.md`, `plans/gpt_remaining.md` and this log against
  source, test registration, host/firmware builds and targeted independent code
  inspection. The full modernization is not complete. The previous 32/6/2
  summary disagreed with its table (34/4/2). After recognizing existing GP-19
  ownership and adding the GP-12 component, the current table has 36 partial,
  2 missing planned subsystems (GP-25/GP-38), and 2 missing optional tasks.
  None has full source-plan acceptance evidence.
- Corrected stale GP-11/GP-13/GP-14 descriptions: bounded durable operation IDs,
  admission/dispatch/terminal records and identified PC STOP/RENEW/meter status
  already exist. They do not provide boot/session fencing, command ACK/NACK,
  atomic budget/occurrence admission, compaction or hardware qualification.
- Added C11 `shared/control/budget.{h,c}` for GP-12 / GR-13 / GR-21 / GR-32
  component work: unknown initial inventory, unusable reserve, shared live water
  reservations, per-zone rolling-24h charges, minimum intervals up to 24h,
  maintenance draw accounting without plant attribution, and refund fencing
  after dispatch intent. Bounded measured uncertainty and excess draw are charged
  rather than clamped to the requested dose. Unknown/unbounded accounting fences
  future admission, even after refill/time advancement; conservative charges
  must not be displayed as measured delivery.
- All ledger work scans at most 16 slots. Full storage rejects admission rather
  than evicting live reservations/unexpired debits. ID high-water survives slot
  expiry/cancellation within this context; it is not itself durable. No UTC input
  can expire charges. Rebase for unknown reboot downtime retains restrictions
  for another 24h; an external validated encoder/owner is still required.
- Added `tests/unit/test_budget.c`, source/test CMake entries and FILE-INDEX entry.
  Review identified undercharging when known volume addition overflowed; the
  implementation now saturates the accounting charge and fences admission.
  Seventeen cases cover unknown inventory/volume, shared reservations, caps,
  interval/24h boundaries, no post-dispatch refund, exact-once settlement,
  excess draw, refill preservation, reboot rebase, capacity and overflow.
- Verification at base revision `0c44345` plus existing uncommitted work:
  pre-change host suite 178/178; post-change host suite 179/179 (65 unit,
  8 integration, 4 RTOS, 102 scenario), using Debug/warnings-as-errors. Standalone
  budget ASan+UBSan and UBSan executions pass 17/17 cases. Full project sanitizer
  and browser acceptance were not run. `git diff --check` passed.
- All four configured firmware build/resource gates pass. The new C source
  compiles for CCU; unused sections are discarded because no product owner uses
  it yet. CCU remains 318,852 B text / 290,636 B BSS. A dedicated size probe
  measured 824 B/context on host and Cortex-M0+. No new target context is
  allocated, and target stack/timing evidence is not claimed. Nested make still
  emits a jobserver warning; historical clock-synchronization issues remain open.
- **Not completed:** atomic budget/journal transactions, campaign caps, LEVEL
  calibration/refill history, replacement of separate maintenance accounting,
  safe dispatch revalidation, audited uncertainty recovery, shared host/target
  owner, product API/UI integration and crash/hardware acceptance. This increment
  is deliberately a component, not an alternative production admission path.
  See `plans/gpt_remaining.md` for the remaining dependency gates. No commit or
  push was made.

## GP-07 Bounded Scheduler Catch-Up
### Requirements: —

- Replaced the silent large-jump lookback clamp with bounded, resumable day-slot
  scanning. Completion, backward corrections, multi-day windows and deferred
  restored claims are covered by regressions; repeated restores do not recount
  misses. Negative scheduler epochs are explicitly rejected, and boundary
  arithmetic saturates without signed overflow.
- Full host CTest passed 178/178; scheduler tests also passed with UBSan. The
  host/firmware build recompiled the scheduler and linked CCU firmware within its
  size gate. No clock-skew warning appeared, but generated object timestamps were
  behind source timestamps and the system clock remained unsynchronized.
- The work limit counts day slots, not measured target execution time. Durable
  production claim/watermark recovery and full-loop latency qualification remain
  open; GP-07 is not complete.

## GP-18 Operation Store Increment
### Requirements: —

- Added a host-only bounded bus-service prototype for single outstanding
  transactions, safety-priority cancellation, exact response correlation,
  bounded waits and explicit uncertain-send/bus-fault outcomes. Reviews led to
  removal of protocol retransmission without node replay protection and to
  reserving the old response window before a preempting safety transmission.
  The prototype is not wired into target firmware: remote UART idle detection,
  framing, session authority and saturated safety-queue handling remain open.
  Full host CTest passed 177/177; firmware cross-build passed size gates.
- Build clock-skew diagnosis: the VM clock is approximately two hours behind
  the CIFS server which timestamps build outputs. Build-only future timestamps
  were normalized without changing source files. This is temporary: new builds
  can recreate future timestamps. `timedatectl set-ntp true` reports NTP is not
  supported, and noninteractive sudo requires a password, so system clock
  synchronization could not be performed in this environment.
- Added host-tested PC polling primitives with operation and exact link
  session/sequence matching, bounded timeout and send-failure backoff. Target
  polling is deliberately disabled: review found the UART can transmit only
  one frame at a time, and the candidate scheduler could preempt STOP or collide
  with a response. Unsolicited target PC status is ignored until a verified
  single-master arbiter and turnaround policy exist. All 176 registered host
  tests and the target cross-build pass; bus timing remains unqualified.
- PC reset now rejects active work, unverified stops and latched physical
  hazards; it preserves the operation-ID fence and terminal meter evidence on
  accepted resets. Stop verification requires valid no-flow telemetry, and new
  starts reject lockout flags even if the state is otherwise idle. The complete
  175-test host suite and PC firmware size gate pass. These protections are RAM
  only: boot currently clears hazard evidence, and no evidence-bearing recovery
  or reboot-safe lockout mechanism exists. Do not treat reboot as safe recovery.
- The PC now rejects non-increasing identified START IDs within its current
  power session while retaining idempotence for the active ID. Its in-memory
  high-water mark survives `irr_pc_reset`, but not initialization or power loss;
  durable session/epoch fencing remains required before claiming reboot replay
  protection. Legacy ID-zero starts are refused after an identified operation.
  PC/node tests and the complete 175-test host suite pass; firmware size gates
  pass. Controller/PC allocator synchronization remains an open integration risk.
- PC status now carries operation-correlated meter volume and explicit validity.
  Quality is accumulated per operation and latched at terminal: a sensor fault
  cannot later become a valid dose merely because a subsequent sample recovers.
  PC faults propagate to the CCU and prevent success; matched PC status is also
  accepted while isolating. Target flow hardware remains unqualified and fails
  closed. Clean host and target builds and 175/175 CTest tests passed. This
  changes the protocol-v2 status payload length; mixed earlier v2 peers reject
  it rather than interoperate. Target status polling, hardware qualification,
  freshness and reboot-persistent replay fencing remain open.
- Durable terminal accounting now distinguishes unknown water volumes using
  `IRR_OPERATION_VOLUME_UNKNOWN`, which survives journal recovery. The common
  meter latches the maximum observed positive reading; no observed reading after
  dispatch remains unknown. Destination attribution is unknown without evidence,
  and uncertain stop/isolation is not assigned a fabricated numeric bound. The
  coordinator, store and runtime tests pass, as do all 175 registered CTest tests;
  the CCU cross-build passes its size gate. Target meter reporting, explicit
  measurement quality, sentinel-aware budget/history/UI consumers and physical
  reconciliation remain open. Zero meter feedback cannot yet prove a valid zero.
- Exposed operation-scoped stop and abort-all through `CcuRuntime` and its C
  bridge. Results distinguish accepted asynchronous active stops from durably
  cancelled queued work. Invalid stop timestamps are rejected; abort-all remains
  available even with an invalid timestamp. Status filtering now accepts
  appropriately correlated PC and VC acknowledgements during `Aborted`.
  Runtime tests and all 175 registered CTest tests pass; the CCU cross-build
  passes its size gate with the existing clock-skew caveat. External API routing,
  terminal-completion reporting and hardware qualification remain open.
- Added coordinator-level operation-ID-scoped stop and explicit `abortAll`.
  Queued stops preserve FIFO order and durably record cancellation when storage
  is attached; a failed or unavailable store fences admission. Active stops use
  the bounded isolation path and return request acceptance, not proof of a
  durable terminal. Coordinator tests pass (43 cases), the complete host suite
  passes 175/175, and clean firmware cross-builds pass size gates. External API
  routing, resume and hardware qualification remain open.
- GP-04 containment: coordinator `Aborted` now attempts bounded PC stop and VC
  closure before recording a terminal result. An unconfirmed stop inhibits its
  known shared-PC scope (all destinations if unknown), and an unconfirmed closure
  inhibits the affected scope. Close acknowledgement requires a close request;
  VC-open waits honor the operation deadline. Abort accounting preserves observed
  meter feedback. The coordinator's 37 cases and all 175 registered CTest tests
  pass; `wc_ccu` cross-builds within its size gate. Fixed timeouts, feedback
  correlation, persistent inhibition and hardware qualification remain open.
- Journal replay now rejects terminal records inconsistent with dispatch intent
  and successful outcomes carrying a rejection. Recovered post-dispatch work
  blocks new store admissions until resolved, and cannot be finished as success
  without post-restart evidence. Four regression cases were added; physical
  reconciliation remains outside this primitive.
- PC STOP and RENEW now carry an operation ID; RENEW uses a relative permit
  duration and a per-operation sequence. The PC rejects mismatched operations
  and stale sequences, retains the original expiry for duplicate renewals, and
  caps fresh renewals at its local run deadline. Mixed older protocol-v2 peers
  require coordinated upgrade: old STOP/RENEW frame lengths are rejected.
  Automatic renewal scheduling and a recovery STOP_ALL remain open. Full host
  CTest passed 175/175 and all target images cross-built; hardware is untested.
- PC status ACKs now carry the operation ID; the CCU and simulator reject PC
  feedback for a different or unidentified operation. A scenario regression
  covers stale terminal feedback. The target still lacks status polling and
  metered-volume reporting, and session/sequence correlation remains open.
  Full host CTest: 175/175 passed; target firmware build passed with the
  existing clock-skew caveat.
- Added a bounded journal-backed operation store with durable admission,
  dispatch-intent and terminal records. Recovery classifies admitted work
  without dispatch intent separately from potentially dispatched work.
- Added 13 unit cases; the host build and all 174 registered CTest tests pass.
  The build continues to report filesystem clock skew.
- The CCU runtime now attaches the store and requires recovery before admission;
  the coordinator records dispatch intent before actuation and terminal outcomes.
  Queued dispatch rechecks inhibition, terminal-write failure fences admission,
  and ambiguous completion is recorded as uncertain. Uncertain recovery inhibits
  all destinations because shared-PC scope is not yet available at recovery.
- Production storage configuration and physical STOP/CLOSE reconciliation are
  not implemented, so the target runtime remains fail-closed. Direct coordinator
  and simulator users without a store still use volatile behavior. Scheduling,
  resource reservations and journal compaction remain open.
- Added a blocking boot check derived from live operation-store readiness, with
  a C bridge for target diagnostics. An unconfigured or failed store now revokes
  readiness; this does not add or qualify a target storage backend. The CCU
  target compiled and linked, and 174/174 host CTest tests passed.
- PC stop waits in normal stopping and abort are bounded to two seconds, or end
  immediately on link loss, so valve closure can proceed. An unconfirmed stop is
  classified uncertain. Regression tests cover timeout and link-loss paths;
  the full host suite passed 174/174 with the existing clock-skew build caveat.
- Valve-close confirmation waits in isolation and abort are bounded to one second.
  Link loss or timeout inhibits the affected scope and records uncertain isolation
  rather than success. The fixed budget is not yet based on configured valve
  travel time; command retries and physical recovery remain separate work.

---

## S01 — Reproducible Build and Test Foundation
### Requirements: —

### Goal

Establish a working CMake/CTest skeleton that compiles project code with warnings,
runs a real unit test, and fails correctly: a deliberately wrong expectation must
fail, and an empty test run must not pass. Also create the target separation (shared
C11, PC/VC C11, WC C++17, host-only C++17, per-MCU adapters), pin Unity, add a first
useful units/range-validation primitive with a test, and document host and sanitizer
build commands.

### Results

- Directory layout created per the plan proposal:
  `shared/{comm,proto,config,log,data,control}`, `controllers/{wc/ccu,wc/psu,pc,vc}`,
  `hal/{include,host,mcu}`, `sim/{core,world,bus,fault,scenario}`, `webui`, `testui`,
  `configs`, `scenarios`, `tests`, `cmake`, `docs`.
- CMake targets: `irr_shared_c` (real STATIC lib), `irr_pc`/`irr_vc` (C11 INTERFACE),
  `irr_wc_ccu`/`irr_wc_psu` (C++17 INTERFACE), `irr_hal_host`/`irr_hal_mcu`, `irr_host`.
- Unity pinned at `v2.6.1` via FetchContent; CTest labels `unit`, `integration`,
  `scenario`, `rtos`.
- First primitive implemented: `shared/control/units.{h,c}` — checked 64-bit scaled-unit
  multiply/divide, saturating add/sub, range validation and clamping.
- First unit test: `tests/unit/test_units.c` (17 cases, boundary coverage).
- Warning policy split: project core gets `-Wall -Wextra -Wpedantic -Wconversion
  -Wshadow -Wundef -Wformat=2 -Wnull-dereference`; test executables get the base set;
  vendor (Unity) gets its own flags.
- CI workflow `.github/workflows/ci.yml`; docs in `docs/BUILD.md`.

### Gate verification

- Clean configure/build: OK, no warnings.
- `ctest --test-dir build/host --no-tests=error`: 1/1 passed (exit 0).
- Deliberately wrong assertion: 1/1 failed (exit 8).
- Empty test run with `--no-tests=error`: exit 8 (empty run is an error).
- ASan+UBSan sanitizer build/test: 1/1 passed (exit 0).

### Evidence

- `build/reports/s01-evidence.md` (generated; not committed).
- `build/reports/s01-junit.xml` (generated; not committed).

---

## S02 — Fixed-Hardware Feasibility
### Requirements: SYS-T-017

### Goal

Prove that four firmware skeletons — `wc_ccu.elf` (Pico 2 W), `wc_psu.elf`
(STM32G030K6), `pc.elf` (STM32G030K8), `vc.elf` (STM32G030F6) — each link with
startup code (and FreeRTOS where applied) and stay within their real device
Flash/SRAM regions, plus produce the feasibility artifacts (part/pin matrix,
memory partition plan, blocked-feature register, maps/size reports).

### Results

- Arm GNU toolchain (`gcc-arm-none-eabi` 14.2.rel1) installed to a user-local
  prefix `~/.local/arm-none-eabi-toolchain` (sudo unavailable non-interactively;
  same binaries as `apt install gcc-arm-none-eabi`).
- FreeRTOS kernel pinned at `V11.1.0` (FetchContent, sources only); Cortex-M0
  port used for STM32G0.
- Cross-compile toolchain file `cmake/toolchains/arm-none-eabi.cmake`; firmware
  build entry `firmware/CMakeLists.txt` (separate build dir, `-nostdlib`).
- Self-contained STM32G0 (Cortex-M0+) and RP2350 (Cortex-M33) startup with vector
  tables; shared `FreeRTOSConfig.h`; minimal safe-output `main()` per role.
- Four feasibility artifacts in `docs/`: `capability-matrix.md`,
  `memory-partitions.md`, `blocked-features.md`.

### Gate verification

| Target | Part | Flash | RAM | Link |
| --- | --- | --- | --- | --- |
| pc.elf | STM32G030K8 | 5364 B / 46 KiB (11.4%) | 4512 B / 8 KiB (55.1%) | OK |
| wc_psu.elf | STM32G030K6 | 5364 B / 14 KiB (37.4%) | 4512 B / 8 KiB (55.1%) | OK |
| vc.elf | STM32G030F6 | 5364 B / 14 KiB (37.4%) | 4512 B / 8 KiB (55.1%) | OK |
| wc_ccu.elf | RP2350 | 148 B / 4 MiB (~0%) | 0 B / 512 KiB (0%) | OK (placeholder) |

All four ELFs link within device regions with no host-only symbols; `.map`,
`.hex`, `.bin` and size reports produced.

### Known limitations / deferred

- Exact Flash/SRAM datasheet values are UNVERIFIED (planning values used); ST and
  Pi product pages were unreachable during review.
- Schematic pin mappings unconfirmed (see `docs/capability-matrix.md`).
- CCU FreeRTOS + Pico SDK + lwIP integration deferred (S02 skeleton is a
  memory-region placeholder).
- Real bootloader bring-up deferred (16 KiB region reserved only).

### Evidence

- `build/reports/s02-evidence.md` (generated; not committed).
- `build/reports/s02-size-report.md` (generated; not committed).

---

## S03 — Core Contracts, Clock and Event Engine
### Requirements: SIM-T-005, SYS-T-015, SYS-T-016

### Goal

Build the deterministic foundation: fixed-width time/sensor-quality/event/command
contracts, a virtual monotonic clock, and an event engine ordering events by
`(time_us, priority, device_id, insertion_sequence)` with next-deadline
advancement, pause/step, reset generations and a canonical trace. Add a minimal
FreeRTOS (POSIX) adapter proving the same core functions run under a real
scheduler.

### Results

- `shared/control/time.{h,c}` — monotonic `irr_time_us` (int64, saturating) and
  `irr_calendar_t` (validity + UTC offset), kept strictly separate.
- `shared/control/quality.h` — sensor quality enum + scaled telemetry value.
- `shared/control/event.{h,c}` — event types and deterministic total order.
- `shared/control/command.{h,c}` — bounded fixed-capacity command-output ring.
- `sim/core/engine.{h,c}` — deterministic engine: sorted event queue, generation
  on reset (stale callbacks discarded), zero-time loop bound, pause (no hidden
  time), canonical trace.
- `irrigation-rtos-smoke` — FreeRTOS POSIX port + task/queue driving the shared
  engine (real-time only).

### Gate verification

- Trace determinism, pause-no-hidden-time, stale-callback-after-reset,
  equal-time precedence, zero-time bound, overflow boundaries: all pass
  (`test_time`, `test_engine`).
- RTOS adapter smoke passes (task + queue -> engine -> 4-event trace).
- ASan+UBSan build passes all 4 tests; project warnings clean.

### Known limitation

- FreeRTOS software-timer daemon (`configUSE_TIMERS=1`) hangs under the V11.1.0
  POSIX port when it is the first scheduled task; smoke uses task+queue only.
  Timer/watchdog integration deferred to S19 (recorded, not passed silently).

### Evidence

- `build/reports/s03-evidence.md` (generated; not committed).

---

## S04 — Configuration and Scenario Harness First
### Requirements: SIM-F-002

### Goal

Build the file-driven foundation for behavioral tests: a versioned YAML
configuration schema (topology, capabilities, profiles, initial physical state)
and a scenario schema (timestamped inputs + `always`/`never`/`eventually_within`
assertions), parsed by a pinned `yaml-cpp` with a headless runner.

### Results

- `sim/scenario/config.{h,cpp}` — config schema v1 with strict validation
  (schema version, unknown fields, duplicate YAML keys, duplicate IDs,
  outlet range, unknown units, networks-without-PC).
- `sim/scenario/scenario.{h,cpp}` — scenario schema v1 with assertion parsing.
- `sim/scenario/yaml_util.{h,cpp}` — duplicate-key detection via the yaml-cpp
  event parser (yaml-cpp silently keeps the last duplicate otherwise).
- `sim/scenario/runner.{h,cpp}` — deterministic observation timeline + assertion
  evaluation + JSON report.
- `irrigation-sim` CLI — exit 0 (pass), 1 (assertion failure), 2 (schema error);
  writes the JSON report to `--workdir` (default `<exe-dir>/../scenario-runs`,
  e.g. `build/host/scenario-runs`, so it never lands in the repo root).
- yaml-cpp pinned at 0.8.0 (host-only; not linked into targets).
- Named fixtures `configs/{default,standalone,maximum}.yaml` (maximum = 32 VC);
  example scenarios under `scenarios/`.

### Gate verification

- Invalid schema rejected (schema version, unknown fields/units, duplicate keys,
  duplicate IDs, bad references, outlet range) — `test_config` passes.
- Failed assertion → nonzero exit (1); missing/parse error → exit 2; pass → 0.
- Per-case storage isolation (`<workdir>/<id>.json`) and repeat-run determinism.
- `always`/`never`/`eventually_within` semantics covered by `test_scenario`.
- ASan+UBSan build passes all 6 tests.

### Note

- Fixture scenarios are runnable harness examples, not acceptance scenarios
  (those require real controller behavior at S10-S12).

### Evidence

- `build/reports/s04-evidence.md` (generated; not committed).

---

## S05 — Serialization Codec v1
### Requirements: COM-T-005, COM-T-006

### Goal

A versioned packed binary codec plus CRC24 for the shared protocol (pure C,
linked into host and MCU targets), with explicit resource limits and byte
budgets; a JSON codec for golden vectors; a fixed-record storage probe; and
negative/fuzz tests.

### Results

- `shared/comm/crc24.{h,c}` — CRC-24/OpenPGP (canonical vector 0x21CF02).
- `shared/comm/message.h` — minimal two-type catalog (ping, telemetry).
- `shared/comm/codec.{h,c}` — versioned packed codec: version+type+payload+CRC24,
  little-endian, rejects unknown version/type, short/trailing bytes, CRC
  mismatch, overflow; per-type byte budget (ping 9 B, telemetry 26 B).
- `shared/comm/codec_json.{h,c}` — strict JSON codec (rejects NaN/Inf, unknown/
  missing fields, trailing).
- `shared/data/storage.{h,c}` — fixed-record storage probe with CRC24 integrity
  and a 32-bit min-serialization fallback.
- Codec + CRC24 linked and exercised (`hal/mcu/codec_exercise.h`) in all four
  target skeletons; resource reports refreshed.

### Gate verification

- CRC24 canonical vector; byte-exact round-trip; trailing/short/CRC/version/type/
  overflow rejected; JSON round-trip + NaN/unknown/missing/trailing rejected.
- Fuzz: all single-bit mutations of a valid frame rejected (208/208).
- Storage probe round-trips; corruption detected; u32 min path round-trips.
- ASan+UBSan passes all 9 tests.
- Target refresh: STM32G0 images 5940 B flash / 4512 B RAM (codec adds ~576 B).

### Evidence

- `build/reports/s05-evidence.md` (generated; not committed).
- `build/reports/s05-size-report.md` (generated; not committed).

---

## S06 — Transport, Discovery and Link Supervision
### Requirements: COM-F-001, COM-T-007, COM-T-011

### Goal

A link layer (addressing, sessions, sequencing, supervision) over the S05 codec,
a virtual byte-timed half-duplex bus exposing only UART-observable outcomes,
serial-based discovery/address assignment, a documented wire budget, and the
standalone diagnostic CLI contract; verified against SC01-SC12 on the virtual
transport.

### Results

- `shared/comm/link.{h,c}` — link frame (dst/src/session/seq + CRC24) and a
  per-link supervisor: one outstanding request, bounded retries, sessions,
  terminal-command fencing, bounded response cache, idempotent lease renewal.
- `shared/comm/transport.{h,c}` — virtual bus: delivered frames, collisions,
  corrupt bytes, silence; truncation + corruption-injection hooks.
- `shared/comm/discovery.{h,c}` — bit-serial trie search; duplicate-serial and
  over-capacity bounded faults.
- `shared/comm/wire_budget.{h,c}` — byte/frame/scan/poll/lease/utilisation.
- `shared/comm/host_adapter.{h,c}` + `shared/comm/cli.h` +
  `docs/standalone-diagnostic-cli.md` — host serial-adapter + CLI contract.
- Link layer linked + exercised in all four target skeletons; resource report
  refreshed.

### Gate verification

- Link frame round-trip; CRC/short/overflow rejected; supervisor retries,
  stale/duplicate handling, cache eviction, terminal fencing, lease
  idempotency, session/sequence rollover.
- Transport collision/corruption/silence/truncation+resync.
- Discovery 32 unique -> 1..32; duplicates and >32 detected.
- Wire budget at 115200 8N1 for 32 VC (byte ~86 us, lease > poll+scan+active).
- SC01-SC12 protocol-level handlers pass; ASan+UBSan passes all 15 tests.
- Target refresh: STM32G0 images 6580 B flash / 4512 B RAM (codec+link ~1216 B
  over S02 skeleton).

### Evidence

- `build/reports/s06-evidence.md` (generated; not committed).
- `build/reports/s06-size-report.md` (generated; not committed).

---

## S07 — Durable Storage and Recovery
### Requirements: FLS-T-001, FLS-T-002, FLT-T-002, WC-T-012

### Goal

Bounded media adapters with error injection (NOR/FRAM/SD/MCU flash), explicit
record encoding/validation, two-slot config commit and recovery, an
append/recovery primitive, and revision staging/reconciliation with a safe
unarmed fallback; verified against interruption at every boundary and reopen
after restart.

### Results

- `shared/data/media.{h,c}` — NOR/FRAM/SD/MCU-flash adapters + fault injector
  (whole-op failure and torn-write-after-N-bytes).
- `shared/data/record.{h,c}` — record encoding with magic/version/length/CRC24.
- `shared/data/config_store.{h,c}` — two-slot commit/recovery; record CRC is
  the atomic commit point.
- `shared/data/append_log.{h,c}` — bounded linear append/recovery primitive.
- `shared/data/revision.{h,c}` — staging/commit/reconciliation + persisted
  safe unarmed fallback.

### Gate verification

- Media NOR/FRAM/SD semantics, bounds, fault + torn-write injection.
- Record round-trip + magic/CRC/length/short rejection.
- Config store torn-write recovery matrix (tear points 0/4/8/12/16/18) always
  recovers the prior valid slot; reopen-after-restart recovers from the medium
  only.
- Append log round-trip, torn-tail discard, capacity enforcement.
- Revision unarmed/armed/fallback/unarm persistence across reopen.
- ASan+UBSan passes all 20 tests. Host-side only; no target relink this step.

### Evidence

- `build/reports/s07-evidence.md` (generated; not committed).

---

## S08 — Physical World, Sensors and Fault Injection
### Requirements: FLT-T-002, SIM-T-006

### Goal

Water-conserving tank/pipe/pump/valve models with pulse flow capture, pressure
dynamics and bounded soil/environment evolution; a full telemetry catalog;
scoped fault injection through model inputs; and recording/replay with
numerical diagnostics.

### Results

- `sim/world/{tank,pipe,pump,valve,flow_meter,soil}.{h,cpp}` — first-order
  physical models with strict conservation.
- `sim/world/sensors.{h,cpp}` — raw/calibrated telemetry with capability/quality.
- `sim/world/fault.{h,cpp}` — scoped electrical/hydraulic/communication/storage
  fault injection.
- `sim/world/recorder.{h,cpp}` + `sim/world/system.{h,cpp}` — recording/replay,
  diagnostics and a closed conservation path.
- `cmake/unity.cmake` — enabled Unity double-precision assertions.

### Gate verification

- Conservation (mass-balance residual 0); empty-tank no-flow; tank clamping.
- Integration-step convergence toward analytic e^-1; pulse resolution;
  priming/coast; unobservable parallel-valve fault; soil profile bounds.
- Sensors VALID/STALE/UNSUPPORTED; scoped faults via model inputs only.
- ASan+UBSan passes all 22 tests. Host-only C++; no target relink this step.

### Evidence

- `build/reports/s08-evidence.md` (generated; not committed).

---

## S09 — Independent PSU Behavior
### Requirements: —

### Goal

PSU power coordination in a static-state C++ `PsuController` (no heap/exceptions/
RTTI) that reuses the C telemetry primitive: supply checks, CCU boot enable,
downstream-rail authorization, battery/temp/rail monitoring, CCU-loss policy,
requested shutdown, local protection priority, indicator patterns and an
update-recovery power-state interface; with a measured Flash/RAM footprint.

### Results

- `controllers/wc/psu/psu_controller.{h,cpp}` — static-state controller with a
  two-step bring-up (Off -> RailsUp -> On), local-protection latch, CCU-loss
  grace, mains/battery source selection and standalone-PC external-rail
  preservation.
- `controllers/CMakeLists.txt` — `irr_wc_psu` promoted to a STATIC library.
- Target build links the C++ controller via a C bridge (`irr_psu_selfcheck`).

### Gate verification

- Rail failure and unavailable feedback -> fail-safe latched fault.
- CCU reset with PSU alive (rails held, CCU reboot); CCU-loss grace expiry ->
  controlled shutdown.
- Mains-to-battery transition; critical temperature -> fault.
- Shutdown preserves the standalone-PC external rail; update preserves power
  state. Protections are local (no HTTP dependency).
- ASan+UBSan passes all 23 host tests.

### Measured footprint

PsuController adds +892 B flash / +20 B RAM on STM32G030K6 (wc_psu 7468 B text,
52.1% of the 14 KiB app region).

### Evidence

- `build/reports/s09-evidence.md` (generated; not committed).
- `build/reports/s09-size-report.md` (generated; not committed).

---

## S10 — PC Local Actuator and Safety Core
### Requirements: PC-T-004, PC-T-005, PC-T-006

### Goal

PC pump/valve ownership as a C11 `irr_pc_t` context: output ownership with a
state/guard table, local permits and terminal STOP fencing, pulse accounting,
startup/stop envelopes and verified stop, symptom detectors with common-cause
exclusions, a single reserve-pump attempt, and durable operation/counter records;
with a measured Flash/RAM footprint.

### Results

- `controllers/pc/pc_controller.{h,c}` — C11 controller (explicit context, no
  heap/C++ runtime): OFF/IDLE/PRIMING/DELIVERING/COASTING/STOPPED/FAULT state
  machine, protection lattice, pump reserve, cumulative + dose meters.
- `irr_pc` promoted to a STATIC library; linked into the `pc` target.
- `tests/unit/test_pc.cpp` — 18 tests, including a closed-loop hydraulic run.

### Gate verification

- Safe outputs on every reset/lease/pressure/time/volume fault; terminal STOP
  fences stale START/RENEW; reserve tried once (only on verified pump failure,
  never a flow/pressure symptom) with dose/meter preserved.
- Protections: wet, sensor fail (no volume claim), pressure disagreement >5%
  (common-cause excluded), blockage, empty tank, stuck-open/stuck-closed,
  sustained post-stop flow lockout.
- Infeasible dose rejected before actuation; standalone isolation lockout with
  manual-intervention indication and no false stopped-flow claim.
- Closed-loop `HydraulicSystem`: STOPPED + dose/stop verified, bounded overshoot,
  mass conservation. ASan+UBSan passes all 24 host tests.

### Measured footprint

PcController adds +2548 B flash / 0 B RAM on STM32G030K8 (pc 9124 B text, 19.4%
of the 46 KiB app region).

### Evidence

- `build/reports/s10-evidence.md` (generated; not committed).
- `build/reports/s10-size-report.md` (generated; not committed).

---

## S11 — VC Core
### Requirements: VC-F-001, VC-T-001, VC-T-002, VC-T-003

### Goal

VC valve ownership as a C11 `irr_vc_t` context: addressed commands, lease expiry
and safe boot, position/electrical diagnostics with optional sensors, LED
identification/status, per-boot counters and two-slot persistent identity; with
a measured Flash/RAM footprint.

### Results

- `controllers/vc/vc_controller.{h,c}` — C11 controller (explicit context, no
  heap/C++ runtime): OFF/IDLE/OPENING/OPEN/CLOSING/FAULT, addressed command
  gate, lease expiry, bounded stuck detection, LED, identity persistence.
- `irr_vc` promoted to STATIC; controller + storage primitives linked into the
  `vc` target.
- `tests/unit/test_vc.c` — 13 tests.

### Gate verification

- Valve OFF at boot/reset; addressed-only commands; lease expiry de-energizes;
  stale renewal rejected (no reactivation); retransmitted renewal idempotent.
- Optional sensors skip mechanical confirmation (no fabricated mismatch);
  commanded-vs-mechanical distinction with bounded stuck detection.
- Missing electrical sensor -> SENSOR fault; open/short coil -> COIL fault.
- LED identify/status; per-boot counters; identity survives reload; writes
  bounded to one commit per boot (valve controller writes nothing).
- ASan+UBSan passes all 25 host tests.

### Measured footprint

VcController adds +2460 B flash on STM32G030F6 (vc 9036 B text, 63.1% of the
14 KiB app region); +128 B bss is the self-check FRAM stand-in for external FRAM.

### Evidence

- `build/reports/s11-evidence.md` (generated; not committed).
- `build/reports/s11-size-report.md` (generated; not committed).

---

## S12 — WC Commissioning and Delivery Coordinator
### Requirements: WC-T-007, WC-T-008

### Goal

WC-specific orchestration as C++17 classes (no parallel C orchestration):
device inventory/topology with serial binding and replacement, per-link
supervision with conservative lease bounds, and a serialized delivery sequencer
that drives the C actuator cores through commands only; with a measured
footprint on the CCU target.

### Results

- `controllers/wc/ccu/wc_coordinator.{h,cpp}` — `CommissioningCoordinator`,
  `DeviceSupervisor`, `WateringCoordinator` (bounded member state, no
  heap/exceptions/RTTI).
- `irr_wc_ccu` promoted to STATIC; linked into the `wc_ccu` target.
- `tests/unit/test_wc_coordinator.cpp` — 11 tests driving real `irr_vc_t` /
  `irr_pc_t` cores.

### Gate verification

- Full delivery to Done with real cores; lost VC ACK keeps the pump waiting;
  simultaneous requests serialized with separate accounting; conservative lease
  bound forces renew before the PC permit.
- PC-only loss aborts + closes VC; VC-only loss stops PC immediately; uncertain
  closure inhibits the destination; aborted dose never resumes on reconnect.
- Replacement preserves history and requires re-arm; conflicts rejected.
- ASan+UBSan passes all 26 host tests.

### Measured footprint

Coordinator classes add +1496 B flash / 0 B RAM on RP2350 (wc_ccu 2852 B text;
stack-instantiated, no static state).

### Evidence

- `build/reports/s12-evidence.md` (generated; not committed).
- `build/reports/s12-size-report.md` (generated; not committed).

---

## S13 — Scheduling, Moisture Campaigns and Standalone Handover
### Requirements: PC-F-002

### Goal

Shared C11 scheduling primitives usable by WC and standalone PC: recurrence +
persisted occurrence claims with missed-occurrence policy and time guards;
bounded moisture doses with post-soak validation and rolling reservations; and
explicit PC-program load/read-back/enable with AUTO/SLAVE handover.

### Results

- `shared/control/scheduler.{h,c}` — recurrence, occurrence claims, missed policy,
  civil/epoch and weekday helpers.
- `shared/control/moisture.{h,c}` — bounded dose + soak + rolling daily cap.
- `shared/control/standalone.{h,c}` — program load/read-back/enable + mode fencing.
- Modules added to `irr_shared_c` and linked into the `pc` target.

### Gate verification

- Calendar/epoch round-trip; daily/weekly/N-days recurrence; night window crosses
  midnight correctly; backwards clock never re-claims; forwards jump skips+counts
  missed (SC19-SC22).
- Dry sensor doses once in window; soak validates target; no premature repeat;
  daily cap bounds repeat watering; stale sensor inhibits (SC16-SC18, SC24, SC66,
  SC68).
- Program valid only after read-back; enabled only explicitly; AUTO requires a
  verified+enabled program; mode change rejected during delivery (SC55-SC56, SC88).
- ASan+UBSan passes all 29 host tests.

### Measured footprint

Scheduler + moisture + standalone add +2388 B flash / 0 B RAM on STM32G030K8
(pc 11512 B text, 24.5% of the 46 KiB app region).

### Evidence

- `build/reports/s13-evidence.md` (generated; not committed).
- `build/reports/s13-size-report.md` (generated; not committed).

---

## S14 — Checks, Maintenance and Local User Interface
### Requirements: PC-F-003, WC-T-009

### Goal

WC C++17 boot-integrity and check-run coordination with bounded deadlines and
dependency-based readiness; C11 maintenance operations through normal actuator
ownership; and local UI state with a fault-clear vs acknowledgement distinction.

### Results

- `controllers/wc/ccu/check_coordinator.{h,cpp}` — `BootIntegrityCoordinator` +
  `CheckRunCoordinator`.
- `shared/control/maintenance.{h,c}` — fill/blow-out, refill, counters,
  ready-for-power-off.
- `shared/control/calibration.{h,c}` — validated setpoint edits.
- `shared/control/local_ui.{h,c}` — fault condition vs ack, LED priority.
- Modules linked into the `pc` and `wc_ccu` targets.

### Gate verification

- Boot readiness requires all blocking checks; dependency failure degrades the
  dependent scope; deadlines bounded; optional checks do not block. No automatic
  hydraulic startup test.
- Check runs: BUSY, cancellation, reboot -> incomplete (never PASS), skipped/
  unsupported checks listed and never fabricated as PASS.
- Fill/blow-out bounded and dose-free; refill reconciles + preserves consumption;
  counter reset retains lifetime; ready-for-power-off requires stop+flush.
- Calibration rejects order violations and infeasible budgets; valid edits audited.
- Fault ack while condition persists stays inhibited; LED priority preserved.
- ASan+UBSan passes all 33 host tests.

### Measured footprint

- pc (maintenance+calibration+local_ui): +300 B flash / 0 B RAM.
- wc_ccu (check coordinators): +492 B flash / 0 B RAM.

### Evidence

- `build/reports/s14-evidence.md` (generated; not committed).
- `build/reports/s14-size-report.md` (generated; not committed).

---

## S15 — Historical Data, Reports and Query Services
### Requirements: FLS-T-008

### Goal

Durable telemetry/event/check-run history over the S07 media primitives, bounded
raw-range/cursor and aggregation queries, identity/water/counter preservation,
and retention/eviction with gap-visible partial history on media loss.

### Results

- `shared/data/history.{h,c}` — bounded ring store with wrap/eviction, reboot
  recovery, and CRC-visible gaps.
- `shared/data/query.{h,c}` — range/cursor queries and min/max/mean/count/gap
  bucket aggregation with exact edges.
- `shared/data/persist.{h,c}` — serial/calibration/water/counter/time snapshot
  over the two-slot store.
- Linked into the `wc_ccu` target.

### Gate verification

- Reboot recovery, ring wrap (bounded retention), torn-write and SD-removal gaps
  visible (not fabricated), fast capacity population kept bounded.
- Aggregation on exact bucket edges; invalid samples visible as gaps and never
  averaged; uncertain time preserved separately, never bucketed.
- Identity/counters round-trip; media loss returns defaults with identity_valid
  = false.
- ASan+UBSan passes all 36 host tests.

### Measured footprint

- wc_ccu (history+query+persist+deps): +4076 B flash / 0 B RAM (512 B bss is
  self-check backing only).

### Evidence

- `build/reports/s15-evidence.md` (generated; not committed).
- `build/reports/s15-size-report.md` (generated; not committed).

---

## S16 — Host Update and Recovery Workflow
### Requirements: —

### Goal

Manifest-driven chunked image transfer with durable progress and explicit
activation states, per-role recovery and safe-output behavior, and
interrupted-transfer/wrong-image rejection.

### Results

- `shared/comm/hash.{h,c}` — CRC-32 content hash (one-shot + streaming).
- `shared/data/update.{h,c}` — staged-transfer state machine over the two-slot
  store + staging region, with durable progress and IDLE/STAGING/ACTIVE states.
- Linked into the `wc_ccu` target.

### Gate verification

- Maintenance ownership required; fixed-hardware roles report UNAVAILABLE;
  wrong role/version/length rejected; hash mismatch rejected at finalize.
- Reboot mid-transfer resumes from durable progress and re-verifies the hash;
  torn chunk does not advance progress (retransmit applies exactly once);
  rejection clears the durable record; begin-after-active is BUSY.
- ASan+UBSan passes all 38 host tests.

### Measured footprint

- wc_ccu (hash + update): +744 B flash / 0 B RAM (+192 B bss is self-check
  backing only).

### Evidence

- `build/reports/s16-evidence.md` (generated; not committed).
- `build/reports/s16-size-report.md` (generated; not committed).

---

## S17 — WC API and Browser Workflows
### Requirements: COM-T-012, WC-T-011, WC-T-012

### Goal

Bounded `/api/v1` HTTP service and accessible UI over the real S12-S16
primitives: System Checks, telemetry charts, log/update flows and SSE resnapshot.

### Results

- `shared/comm/json.{h,c}` — bounded JSON writer + strict parser.
- `shared/net/http.{h,c}` — minimal fixed-route HTTP/1.1 core (bounded, chunked SSE).
- `hal/host/socket.{h,c}` — host POSIX TCP adapter.
- `controllers/wc/ccu/check_run_c_api.{h,cpp}` — extern "C" bridge over the C++ coordinator.
- `controllers/wc/api/wc_api.{h,c}` — `/api/v1` routes wired to history/query/update + check-run bridge.
- `apps/wc_server.c` + `webui/{index.html,app.js,style.css}`.

### Gate verification

- Loopback socket integration: status, check-run start/list/cancel, malformed
  command rejected (400), telemetry aggregation (exact bucket edges), update
  begin/chunk/activate, SSE resnapshot. ASan+UBSan passes all 41 host tests.

### Measured footprint

- No target delta (host-validated; on-target lwIP binding deferred to S19).

### Evidence and limitations

- `build/reports/s17-evidence.md` (generated; not committed).
- Playwright/browser + manual mobile/keyboard acceptance BLOCKED: Node.js is not
  installed in this environment; documented as an open gate, not fabricated.

---

## S18 — Simulator API and Browser Workflows
### Requirements: SIM-F-001, SIM-F-009

### Goal

Host-only simulator listener with model edits, fault injection, execution
control (pause/step/speed/reset) and scenario runs; ground truth separate from
WC telemetry; simulator routes excluded from targets.

### Results

- `sim/api/sim_api.{h,cpp}` — world model edits, scoped faults, control, scenarios.
- `apps/sim_server.cpp` (loopback 8081) + `testui/{index.html,app.js,style.css}`.

### Gate verification

- Loopback integration: ground truth, model edit, fault inject/clear, pause
  (no advance), single-step, reset (new generation), scenario run.
- Target route exclusion: no simulator API/mutation symbols in any target ELF.
- ASan+UBSan passes all 42 host tests.

### Measured footprint

- No target delta (host-only).

### Evidence and limitations

- `build/reports/s18-evidence.md` and `build/reports/s18-route-exclusion.md`
  (generated; not committed).
- Playwright/browser + manual mobile/keyboard acceptance BLOCKED (Node.js
  absent); documented as an open gate.

---

## S19 — Consolidate RTOS and Resource Evidence
### Requirements: SYS-T-017

### Goal

FreeRTOS integration beyond smoke (critical-progress independence, bounded queue
overflow, stalled-worker detection), a resource ledger, and refreshed target links.

### Results

- `tests/rtos/rtos_{progress,overflow,stall}.c` + shared `irr_add_rtos_test`.
- `build/reports/s19-resource-ledger.md` (queue/stack budgets, async-driver list).

### Gate verification

- Control progress independent of a slow I/O task; queue overflow drops excess
  without corruption; stalled worker flagged (no silent bypass). Host 45/45,
  sanitizer 41/41 (rtos excluded from ASan), four target links unchanged.

### Measured footprint / limitations

- No target delta (host RTOS work). Host stack measurements do not replace
  target high-water/interrupt-latency (deferred). Host `configUSE_TIMERS=0`
  (POSIX port timer-daemon hang), documented.

### Evidence

- `build/reports/s19-evidence.md` and `build/reports/s19-resource-ledger.md`
  (generated; not committed).

---

## S20 — Final Acceptance and Handover
### Requirements: —

### Goal

SC01-SC96 traceability, clean acceptance run, fixture/concurrent-UI exercise,
catalog reconciliation and handover documentation.

### Results

- `build/reports/s20-traceability.md` — 96-case matrix (78 VERIFIED, 18 PARTIAL).
- `build/reports/s20-acceptance.md` — clean rebuild, sanitizer, target memory.
- `tests/integration/test_concurrent.c` — concurrent WC + simulator listeners.
- `docs/blocked-features.md` (S17-S19 additions) and `docs/BUILD.md` (server execs).

### Gate verification

- Host clean rebuild 46/46; sanitizer 42/42; four target links unchanged.
- Concurrent listeners interleave control traffic, history reads and fault
  injection; ground truth stays on the simulator listener.

### Outcome (reported, not counted as passes)

- The 96 file-driven YAML cases and the end-to-end watering loop were completed
  in the follow-up S21 (see below); Playwright blocked (Node.js absent); target
  high-water/interrupt latency, CCU lwIP runtime and datasheet/pin confirmation
  deferred to hardware bring-up.

### Evidence

- `build/reports/s20-traceability.md` and `build/reports/s20-acceptance.md`
  (generated; not committed).

---

## S21 — Behavioral Scenarios and End-to-End Watering Loop
### Requirements: SIM-F-002, WC-T-008

### Goal

Author all 96 requirement scenarios (SC01-SC96) as file-driven cases against the
real controller cores, and tie the schedule/moisture/manual decision primitives
to the `WateringCoordinator` delivery sequencer through a portable end-to-end
watering loop, while keeping every unit/integration/RTOS test passing.

### Results

- 96 behavioral scenarios (98 files: SC37/SC38 split into PC and VC variants)
  authored and passing, covering SC01-SC96 in the plan's section 9 and 11.4.
- `controllers/wc/ccu/watering_loop.{h,cpp}` — `WateringLoop` (portable C++17, no
  heap/exceptions/RTTI): up to 4 plan entries, one per destination; each entry
  carries an optional recurrence schedule and/or moisture campaign; `step()`
  claims a due schedule occurrence or dry-soil dose only after the delivery is
  enqueued (at-most-once), then advances the coordinator; `manualDeliver()` for
  one-shot requests.
- Wired into `irr_wc_ccu` and the `wc_ccu` firmware target; scenario runtime
  gains `loop.init`/`loop.add`/`loop.manual` actions and `loop.*` observations.
- Three integration scenarios (SC097 schedule, SC098 moisture, SC099 manual)
  drive real deliveries to `wc.done` and assert the release counters.

### Gate verification

- Host clean rebuild: 148/148 (40 unit + 3 integration + 4 rtos + 101 scenario
  files).
- Sanitizer (ASan+UBSan, rtos excluded): 144/144.
- Four target ELFs link within memory regions; `watering_loop.cpp` compiles for
  Cortex-M33 in `wc_ccu`.

### Outcome

- SC097-SC099 are integration cases added on top of the 96 requirement scenarios.
- The loop is controller-side only: CCU `main.c` remains a self-check placeholder,
  and exposing manual/schedule/moisture triggers over the HTTP API is a separate
  on-target integration step (lwIP/Pico SDK deferred to hardware bring-up).

### Evidence

- `build/reports/s21-evidence.md` (generated; not committed).

---

## S22 — Fix RTOS Host-Test Shutdown Deadlock
### Requirements: —

### Goal

The host RTOS tests (`tests/rtos/rtos_{smoke,progress,overflow,stall}.c`)
intermittently hung under `ctest`. `vTaskEndScheduler()` in the FreeRTOS V11.1.0
POSIX port has a shutdown race: `vPortCancelThread()` cancels the idle task and
then `event_signal()` blocks on the idle task's event mutex, while the canceled
idle thread holds that mutex inside `pthread_cond_wait()` and never releases it.
The tick thread (`xTimerTickThreadShouldRun`) is therefore never stopped, so
`main()` stays in `sigwait()` and the test process never exits.

### Results

- All four RTOS tests now terminate by calling `_exit(verdict)` from the
  worker/monitor task once the pass/fail verdict is known, instead of relying on
  `vTaskEndScheduler()` to return control to `main()`.
- `main()` no longer asserts the verdict after `vTaskStartScheduler()`; that code
  is now unreachable because the task exits the process directly.

### Gate verification

- 30/30 clean runs of `rtos_progress` and `rtos_stall` (previously ~30% hang rate).
- Host clean rebuild 148/148 in ~9.5 s; no test hangs.

### Outcome

- The tests still assert the same behaviour (queue overflow, progress
  independence, stalled-worker detection); only the shutdown mechanism changed.
- The POSIX-port `vTaskEndScheduler()` race itself remains in the vendored
  FreeRTOS source; a root-cause patch (cancellation-safe `event_wait`) is
  deferred.

---

## S23 — Browser CORS for the Web UIs
### Requirements: UI-T-004

### Goal

The static `webui/` and `testui/` pages call the APIs at `127.0.0.1:8080/8081`
with absolute URLs. The HTTP layer sent no `Access-Control-Allow-Origin` header
and did not handle `OPTIONS`, so a stock browser blocked the cross-origin fetch
from `file://` and the UIs showed "unreachable".

### Results

- `shared/net/http.c` now emits `Access-Control-Allow-Origin: *`,
  `Access-Control-Allow-Methods: GET, POST, OPTIONS`, and
  `Access-Control-Allow-Headers: Content-Type` on every response (including SSE).
- `OPTIONS` preflight is answered with `204 No Content` after the request is
  fully consumed, without routing, so the connection closes cleanly.

### Gate verification

- `tests/unit/test_http.c` grew `test_cors_headers_present` and
  `test_options_preflight` (7/7 unit cases pass).
- Live check: `GET /api/v1/status` and `OPTIONS /api/v1/check-runs` on both
  servers return the CORS headers with no connection reset.
- Host clean rebuild 148/148; sanitizer build compiles.

---

## S24 — Web UI Rebuild + WC Host API Extensions
### Requirements: UI-F-005, UI-F-006, UI-F-008, UI-F-009, UI-F-011, WC-T-011

### Goal

Rebuild `webui/` into the five-section product UI (Dashboard, Control, Diagnostics,
Configuration, History) described by `requirements/input_documents/webui.md` and
`requirements/input_documents/ui_draft.md`, extend the WC host API so the UI is functional
end-to-end, and add backend + UI acceptance tests. Locked constraints: no build
step (ordered classic `<script>` tags, `file://`-safe), all mutations `POST` with
identifiers in the JSON body/query (the router is exact-match, no path parameters),
and an in-memory host model (never fabricated device reads).

### Results

- **Host model** (`controllers/wc/api/wc_api.c` + new `wc_api_util.h`): file-scope
  `wc_host_model_t` (uptime/battery/flow/capacity, mode, pump, 4 valves, watering
  mode, schedule, 8 lanes, degraded) seeded in `irr_wc_api_init`. Pure helpers
  (`wc_parse_hhmm`, `wc_query_str`, enum string mappers, channel mappers) live in
  a `static inline` header so they are unit-testable without widening the public
  header.
- **New routes**: `GET /telemetry/current`, `GET/POST /control` + `/control/{mode,pump,valves}`,
  `GET/POST /config/{watering,schedule,lanes}`, `GET /config/zones` (read-only stub),
  `GET /history/logs` (channel/cursor/limit pagination via `irr_query_range`),
  `GET /history/export` (bounded CSV/JSON). `/status` gains `degraded`; the SSE
  snapshot gains `mode` and `watering_active`.
- **Frontend**: `webui/index.html` shell + `js/` split into `i18n.js` (en/ru),
  `api.js`, `state.js` (SSE reconnect snapshot), eight components and five section
  modules, with a hash router in `app.js`. English UI with Russian strings retained
  in the ru dictionary.
- **Tests**: `tests/unit/test_wc_api_json.c` (helper boundaries),
  `tests/integration/test_wc_api.c` (per-route happy path, mutation→GET round-trip,
  400/404 paths, pagination, export), `tests/integration/test_concurrent.c`
  (control-vs-checkrun serialization).
- **Docs**: `docs/API.md` route/schema table updated; `README.md` manual-run
  section describes the five sections; `docs/blocked-features.md` records the
  Playwright fallback (Node still absent).

### Gate verification

- `cmake -S . -B build/host -DCMAKE_BUILD_TYPE=Debug -DIRR_WARNINGS_AS_ERRORS=ON`
  and `cmake --build build/host --parallel` clean.
- `ctest -L unit` 41/41, `ctest -L integration` 3/3; full suite 149/149.
- Playwright specs are authored under `webui/` (`package.json`, `playwright.config.js`,
  `tests/acceptance.spec.js`) but cannot run without Node; the SC59/SC60/SC79-SC84
  browser gates stay open in `docs/blocked-features.md` and coverage falls back to the
  C integration suite plus manual `file://` checks.

### Outcome

- The host API remains a stub over an in-memory host model; invalid readings degrade
  to `null`/`unknown`. Zone editing and watering-config persistence (`config_store`)
  are deliberately deferred to later steps.

---

## S25 — Two WC Build Options (Sim + Target) and Pico SDK CCU
### Requirements: SYS-T-017

### Goal

Split the project into two build options: (1) a **simulation platform** on the
host (watering-schedule core, Web UI, RS-485 codec, configs, logs, simulated
hardware) and (2) a **target firmware** build with the full HAL + SDK stack for
compile and RAM/FLASH checks — the RP2350 CCU now links the Pico SDK, FreeRTOS,
lwIP and the cyw43 WiFi driver instead of the previous non-FreeRTOS placeholder.

### Results

- **Two CMake presets** (`CMakePresets.json`): `sim` (host, Debug, tests) and
  `target` (cross, MinSizeRel, size-gated). `README.md` documents both.
- **Pico SDK vendored** into `third_party/pico-sdk` (tag 2.1.1) with the
  `cyw43-driver` and `lwip` submodules initialized (`git submodule update --init`).
- **CCU rebuilt on the real stack** (`firmware/CMakeLists.txt`): `wc_ccu` is now
  an `add_executable` under `pico_sdk_init()` linking `pico_cyw43_arch_lwip_sys_freertos`
  + `pico_stdlib`, with `irr_attach_freertos(wc_ccu CM33_NTZ)`, a CCU
  `FreeRTOSConfig.h` (`hal/mcu/rp2350/freertos/`), `lwipopts.h`
  (`hal/mcu/rp2350/lwipopts.h`) and a `controllers/wc/ccu/main.c` that inits
  stdio/cyw43/FreeRTOS and runs the WC core self-checks.
- **Toolchain relocation fixes** (`cmake/toolchains/arm-none-eabi.cmake` +
  `cmake/toolchains/specs/nosys.specs`): the Debian cross-gcc keeps newlib under
  `.../arm-none-eabi/newlib`, so the specs file is exposed via a repo-local `-B`
  dir and the Cortex-M33 multilib `-L` is added for the Pico SDK link; the
  `-ffreestanding -fno-builtin` pair moved from the shared toolchain flags into
  the STM32G0 targets so the Pico SDK (hosted newlib) does not inherit it.

### Gate verification

- `cmake --preset sim && cmake --build --preset sim` clean; `ctest` 149/149.
- `cmake --preset target && cmake --build --preset target` clean. Size gate:

  | Target | Flash | RAM | headroom |
  | --- | --- | --- | --- |
  | pc | 11812 / 47104 B (25%) | 4512 / 8192 B (55%) | 44% |
  | vc | 9040 / 14336 B (63%) | 4640 / 8192 B (56%) | 43% |
  | wc_psu | 7472 / 14336 B (52%) | 4532 / 8192 B (55%) | 44% |
  | wc_ccu | 304900 / 4194304 B (7%) | 275492 / 524288 B (52%) | 47% |

### Outcome / deferred

- The CCU image now proves the full stack compiles and links within the RP2350
  regions; on-target WiFi credentials and the lwIP-bound HTTP/SSE server remain
  hardware bring-up work (the main task is a compile-level init only).
- TinyUSB and btstack submodules are intentionally not initialized (USB/BLE
  unused); the RP2350 FreeRTOS integration needs a later pass for the real task
  set (bus master, storage worker, HTTP/SSE).

---

## S26 — Simulator Web UI
### Requirements: SIM-F-001, SIM-F-003, SIM-F-004, SIM-F-005, SIM-F-006, SIM-F-007, SIM-F-008, SIM-F-011

### Goal

Rebuild `testui/` into the two-panel device-tree / properties simulator described
by `requirements/input_documents/simui.md`, back it with a new host-only in-memory topology +
hydraulic pressure-propagation model, extend the simulator API to expose and mutate
that model, and persist the configured structure to a JSON fixture. Update
`README.md`, `docs/implementing.md`, `docs/API.md` and `docs/FILE-INDEX.md`.

### Results

- `sim/world/topology.{h,cpp}` — configurable topology (mandatory WC, up to 4 PCs
  seeded with one, four fixed irrigation lines each, 0–30 VCs per line) with
  `makeDefaultTopology()`, `findLine`/`findVc`, `addVc`/`removeVc` (contiguous
  1-based renumbering on remove).
- `sim/world/environment.{h,cpp}` — `SimEnvironment::propagate`: a VC reports
  pressure only when its PC pump is on (and not pump-faulted), its line valve is
  open, the line is not broken, and `physical_sim` is enabled.
- `sim/world/topology_io.{h,cpp}` — strict JSON (de)serialization over the bounded
  shared writer/parser plus host-only `fopen` fixture I/O (not subject to
  `IRR_HTTP_MAX_BODY`). Added `irr_json_end_object_value` to the shared reader for
  nested objects.
- `sim/api/sim_api.{h,cpp}` — 10 new `/api/v1/topology*` routes (GET, settings,
  wc/pc/line/vc mutations, vc add/remove, save/load); `irr_sim_api_set_fixture_path`;
  pressure recomputed on read, after each mutation and in `tick`; `reset` also resets
  the topology to defaults. `apps/sim_server.cpp` gains an optional `--fixture <path>`
  argument.
- `testui/` rebuilt into a two-panel tree/properties UI (`index.html`, `style.css`,
  `js/{api,tree,properties,app}.js`): toolbar (pause/step/reset/speed, physical_sim,
  save/load, scenario), device tree with expand/collapse and per-line VC add/remove,
  and per-object property forms + fault checkboxes; no build step, `file://`-safe.
- Tests: `tests/unit/test_simui_topology.cpp` (seeding, VC bounds/renumbering,
  pressure matrix, JSON round-trip, malformed/out-of-range rejection, file round-trip)
  and `tests/integration/test_simui_api.c` (route shape, mutation→GET round-trips,
  vc add/remove + 30-VC bound, unknown-id 404, malformed 400, save→load).
- Docs: `docs/API.md` §2 (routes + fixture schema), `README.md` §3, `docs/FILE-INDEX.md`,
  and this entry.

### Gate verification

- `cmake -S . -B build/host -DCMAKE_BUILD_TYPE=Debug -DIRR_WARNINGS_AS_ERRORS=ON`
  and `cmake --build build/host --parallel` clean.
- `ctest -L unit` 42/42, `ctest -L integration` 4/4; full suite 151/151
  (42 unit + 4 integration + 4 rtos + 101 scenario files).
- `cmake --preset target && cmake --build --preset target` clean — no topology/
  simulator symbols leak into target ELFs (the new code is `irr_sim`/`irr_sim_api`,
  host-only).

### Outcome

- The topology + pressure model is an approximation (pressure presence, not flow
  conservation); the mass-balance `HydraulicSystem` remains the source of truth for
  scenario physics. Adding more than one PC is deferred (per simui §4). Browser/
  Playwright acceptance remains blocked (Node.js absent), covered by the C
  integration suite plus manual `file://` checks.

### Evidence

- `build/reports/s26-evidence.md` (generated; not committed).

---

## S27 — Sim ↔ WC Model Bridge
### Requirements: SIM-T-008

### Goal

Make the simulator Web UI (8081) drive the physical state that the TIS Web
FrontEnd (8080) reflects, and vice-versa for pump/valve, while keeping the
simulator strictly host-only (target firmware never links it). Consolidate the
two host servers into one process with two listeners.

### Results

- `controllers/wc/api/wc_api.h/.c` — added `IRR_WC_MAX_VALVES`,
  `irr_wc_world_t` (projected capacity/pump/valves/degraded only) and an optional
  host-only `irr_wc_world_source_t` seam with `irr_wc_api_set_world_source`.
  `wc_refresh_world()` projects the registered source into `g_wc.model` at the
  top of `/status`, `/telemetry/current`, `/control` (GET) and `/events`;
  `/control/pump` and `/control/valves` delegate to the source when set (unknown
  valve id → 404) and fall back to the unchanged stubs otherwise.
- `sim/world/wc_projection.{h,cpp}` — pure `irr::projectWcView` implementing the
  field mapping (capacity clamp 0..100 with a zero-capacity invalid guard, pump
  running/available vs `fault_pump`, valve open/available vs `fault_break`,
  coarse `degraded` across WC/PC/line faults).
- `sim/api/sim_api.{h,cpp}` — `irr_sim_api_world_read/set_pump/set_valve` over
  `g_topo` (mutations run `SimEnvironment::propagate`).
- `apps/sim_wc_server.cpp` — replaces `apps/wc_server.c` and
  `apps/sim_server.cpp`: one process, two listeners (8080 WC+webui, 8081
  sim+testui), a single-threaded `select()` loop, and the bridge registered via
  `irr_wc_api_set_world_source`. `start.sh`/`stop.sh` now use the single
  `sim_wc_server` pid.
- Tests: `tests/unit/test_simui_wc_projection.cpp` (capacity clamp, pump, valve,
  degraded, empty-PC guard) and `tests/integration/test_wc_sim_bridge.c`
  (sim→WC capacity/pump/degraded, WC→sim pump/valve, unknown-valve 404).
- Docs: `README.md`, `docs/API.md` (field-mapping table + bridge note),
  `docs/ARCHITECTURE.md`, `docs/BUILD.md`, `docs/FILE-INDEX.md`,
  and this entry.

### Gate verification

- `cmake -S . -B build/host -DCMAKE_BUILD_TYPE=Debug -DIRR_WARNINGS_AS_ERRORS=ON`
  and `cmake --build build/host --parallel` clean.
- `ctest -L unit` 43/43, `ctest -L integration` 5/5; full suite 153/153
  (43 unit + 5 integration + 4 rtos + 101 scenario files). Existing
  `test_wc_api`/`test_concurrent`/`test_sim_api`/`test_simui_api` unchanged
  (no world source registered → stub path byte-for-byte identical).
- `cmake --preset target && cmake --build --preset target` clean — no sim/
  projection symbols leak into target ELFs (`wc_projection.cpp` is `irr_sim`,
  host-only; the `wc_api.c` additions are guarded by the unset-source fallback).

### Outcome

- The projection is presence/level, not flow physics: `flow_ml_min`,
  `battery_pct` and `uptime_s` remain WC stubs. `degraded` is a coarse
  "any fault" signal. Browser/Playwright acceptance remains blocked (Node.js
  absent), covered by the C integration suite plus manual `file://` checks.

### Evidence

- `build/reports/s27-evidence.md` (generated; not committed).

## S28 — Sim ↔ WC VC/Topology Projection
### Requirements: SIM-T-008

### Goal

Make the simulator's VC inventory visible to the TIS Web UI **Configuration →
Zones** step: add a second read-only projection (the network/VC tree) on top of
the S27 physical-field projection, and give every sim VC a unique serial
(`VC-0001`, `VC-0002`, …) so the tree is legible.

### Results

- `sim/world/topology.{h,cpp}` — added `irr::nextVcSerial` (max `VC-%04d`
  numeric suffix + 1, minimum 1; removals leave gaps but a live serial is never
  reused). `makeDefaultTopology()` now seeds its four default VCs with distinct
  serials `VC-0001`..`VC-0004` via a running counter. `handle_topology_vc_add`
  computes `nextVcSerial(g_topo)` *before* `addVc` and stamps the new VC.
- `controllers/wc/api/wc_api.h` — added `IRR_WC_MAX_LINES`/`IRR_WC_MAX_VCS_PER_LINE`,
  `irr_wc_vc_t`, `irr_wc_topology_t`, and a 4th optional `read_topology` callback
  on `irr_wc_world_source_t` (backward-compatible: existing `= {}`/`memset`
  registrations leave it null).
- `sim/world/wc_projection.{h,cpp}` — added `irr::projectWcTopology`: `configured`
  always true, `pcs[0]`'s lines (id 1..4) with their VCs (id, serial, `online`)
  bounded by `IRR_WC_MAX_VCS_PER_LINE`; empty-PC guard projects zero lines.
- `sim/api/sim_api.{h,cpp}` — added `irr_sim_api_world_read_topology` over `g_topo`.
- `controllers/wc/api/wc_api.c` — `wc_read_topology` helper; `handle_config_zones`
  rewritten to emit the projected tree (`{"configured":true,"zones":[{"id":n,
  "vcs":[...]},…]}`) with a real JSON writer, an 8192-byte stack buffer and an
  `overflow → 500` guard, while keeping the byte-for-byte `{"configured":false,
  "zones":[]}` stub when no source is registered.
- `apps/sim_wc_server.cpp` / `tests/integration/test_wc_sim_bridge.c` — register
  `read_topology = irr_sim_api_world_read_topology`.
- `webui/js/sections/configuration.js` — render each zone as a network heading
  plus its VC list (`VC <serial>`) instead of a `JSON.stringify` dump;
  `webui/js/i18n.js` gained `config_network`/`config_vc` (en + ru).
- Tests: `test_simui_wc_projection.cpp` (`test_wc_topology_projection`), a
  distinct-serial + `nextVcSerial` assertion in `test_simui_topology.cpp`, and
  `test_wc_sim_bridge.c` (`test_sim_vc_add_to_wc_zones`, VC add on line 4 →
  `VC-0005` visible under zone 4). All additions live in existing executables,
  so the CTest count is unchanged.
- Docs: `README.md`, `docs/API.md` (§1 zones schema + §2 topology projection),
  `docs/FILE-INDEX.md`, and this entry.

### Gate verification

- `cmake -S . -B build/host -DCMAKE_BUILD_TYPE=Debug -DIRR_WARNINGS_AS_ERRORS=ON`
  and `cmake --build build/host --parallel` clean.
- `ctest --test-dir build/host --output-on-failure --no-tests=error` green:
  43 unit / 5 integration / 4 rtos / 101 scenario = 153/153. Existing
  `test_wc_api`/`test_concurrent` unchanged (no source registered → `/config/zones`
  stub path byte-for-byte identical).
- `cmake --preset target && cmake --build --preset target` clean; no
  `projectWcTopology`/`nextVcSerial`/`read_topology` symbols in any target ELF
  (all new code is `irr_sim`/`irr_sim_api`/`wc_api.c`, host-only; the `wc_api.c`
  additions are guarded by the unset-source fallback).

### Outcome

- The projection is read-only: the sim UI remains the source of truth for VC
  topology; WC→sim VC mutations are out of scope, and `GET /api/v1/devices` is
  unchanged. The system-level "max 32 VCs total" bound is not enforced by this
  host bridge. Browser/Playwright acceptance remains blocked (Node.js absent),
  covered by the C integration suite plus manual `file://` checks.

### Evidence

- `build/reports/s28-evidence.md` (generated; not committed).

## S29 — RS-485 Network Discovery → WC Model
### Requirements: SIM-T-007

### Goal

Replace the S28 direct `projectWcTopology` projection with a real RS-485
network: each simulator VC runs the actual `irr_vc_t` controller core on a
simulated bus, the WC discovers the VCs over the wire (HELLO → serials →
address assignment) and commands them (OPEN/CLOSE) over the same bus, and the
WC builds its own network tree and configuration from the discovered inventory.

### Results

- `shared/comm/message.{h,c}` + `codec.c` — added `IRR_MSG_HELLO`,
  `IRR_MSG_HELLO_ACK` (serial), `IRR_MSG_OPEN`, `IRR_MSG_CLOSE`,
  `IRR_MSG_STATUS`, `IRR_MSG_STATUS_ACK` (open), all within the 32-byte codec
  budget; `codec.c` round-trip tests extended.
- `sim/world/rs485_network.{h,cpp}` (new) — owns an `irr_bus_t` (master + one
  node per VC), one real `irr_vc_t` core per `g_topo` VC, an on-wire discovery
  search (broadcast HELLO, collect `HELLO_ACK` serials with an inter-frame idle
  gap, then `irr_discovery_assign`), a command path (`applyOpen`/`applyClose`
  send link frames over the bus and drive the VC valve state machine), and a
  `snapshot()` that fills `irr_wc_topology_t` (id/serial/`online`/`open`) purely
  from the discovery result.
- `sim/api/sim_api.{h,cpp}` — `g_network` resynced on init and after
  `/topology/vc/add|remove`, `/topology/load`, and control `reset`; stepped in
  `irr_sim_api_tick`; `irr_sim_api_world_read_topology` now reads the discovery
  snapshot instead of the projection.
- `controllers/wc/api/wc_api.{h,c}` — `irr_wc_vc_t` gained `open`;
  `handle_config_zones` emits `open`; `handle_config_lanes_get` derives one lane
  per discovered network when a source is present (stub otherwise).
- `sim/world/wc_projection.{h,cpp}` — `projectWcTopology` removed (the S27
  physical projection is unchanged).
- Tests: `test_rs485_network.cpp` (discovery snapshot, OPEN/CLOSE over the bus,
  empty network), `test_codec.c` (new message round-trips), and the bridge
  integration test asserts the discovery-derived zones/lanes.

### Gate verification

- `cmake -S . -B build/host -DCMAKE_BUILD_TYPE=Debug -DIRR_WARNINGS_AS_ERRORS=ON`
  and `cmake --build build/host --parallel` clean.
- `ctest --test-dir build/host --output-on-failure --no-tests=error` green:
  44 unit / 5 integration / 4 rtos / 101 scenario = 154/154. Existing
  `test_wc_api`/`test_concurrent` unchanged (no source registered → stub path).
- `cmake --preset target && cmake --build --preset target` clean; no
  `Rs485Network`/`applyOpen`/`projectWcTopology` symbols in any target ELF
  (all new code is `irr_sim`/`irr_sim_api`/`wc_api.c`, host-only).

### Outcome

- The WC now learns the VC inventory over RS-485 rather than reading `g_topo`
  directly; the sim's `g_topo` remains the source of truth for *physical*
  topology (which VC exists and on which line), injected as the WC's network
  config during `resync`. The per-VC valve state (`open`) is a real `irr_vc_t`
  output driven by OPEN/CLOSE over the bus (unit-tested); the line-level
  hydraulic pressure model is unchanged, and the schedule-driven watering loop
  is not yet wired into the live HTTP surface.

### Evidence

- `build/reports/s29-evidence.md` (generated; not committed).

---

## S30 — WC Web UI gap closure (PC/VC discovery, tank fullness, network panel, per-VC config, history/maintenance/watering wiring)
### Requirements: —

Implements `plans/wc-webui-implementation-plan.md` (T1–T11). The full gap
analysis is in `plans/wc-webui-gap-plan.md`.

### Changes

- **T1 — device role in discovery:** `shared/comm/message.h` adds
  `irr_dev_role_t` and extends `irr_msg_hello_ack_t` to `{serial, role}`;
  `codec.c` packs/unpacks the role byte (payload 5 bytes, total 10, within the
  32-byte budget). `test_codec.c` round-trips the role.
- **T2/T3 — one bus for all PCs + VCs:** `Rs485Network` now discovers every
  `topo.pcs[*]` (role=PC) and every VC of every line (role=VC) on one bus,
  assigning sequential addresses with the role carried separately (D5 fallback,
  avoids `discovery.c` regressions). `irr_wc_topology_t` gains `pc_count`/`pcs[]`,
  `address` on VCs, `wc_fault_rs485`, and a flat `net_vcs[]` (all-PC) view capped
  at `IRR_WC_MAX_VCS` (32).
- **T4 — `/devices` + `/network`:** `handle_devices` reports real discovered
  PCs/VCs + `found` counts; new `GET /api/v1/network` reports bus health
  (`ok|degraded|fault`) and per-node status. Stub paths are unchanged.
- **T5 — tank capacity/fullness:** `irr_wc_world_t` carries `capacity_ml`/
  `water_ml` (projected in `projectWcView`), emitted by `/telemetry/current`
  and rendered in the Status Card.
- **T6 — network panel:** `webui` renders a Network status panel + per-PC/VC
  rows with online/offline classes (i18n EN+RU).
- **T7 — per-device sensors:** `irr_wc_vc_t`/`irr_wc_net_vc_t` carry sensor
  readings (validity-gated), filled from `VcState`; `GET /api/v1/telemetry/devices`
  renders on Diagnostics.
- **T8 — per-VC config:** bounded (≤32) store in `wc_api.c` keyed by serial;
  `GET/POST /api/v1/config/vc` (subset-patch, `serial` in body, unknown serial
  → 404 when a source is registered) + a Configuration UI card.
- **T9 — watering history/usage:** `IRR_HISTORY_CH_WATERING` channel;
  `GET /api/v1/history/usage` aggregates retained watering records; rendered in
  History.
- **T10 — maintenance:** file-scope `irr_maintenance_t`; `POST
  /api/v1/maintenance/fill|blowout|load` + `GET /api/v1/maintenance` (exclusive
  ownership via `irr_maint_begin`); Maintenance control in the UI.
- **T11 — WateringLoop wired:** host-only `WateringLoop` runtime in `sim_api.cpp`
  (commissioning + supervisor + coordinator + loop), fed by the WC watering
  schedule via `irr_wc_api_get_watering_cfg` and the discovered network, stepped
  from `irr_sim_api_tick`, applying `VcOpen`/`VcClose` to the RS-485 network.
  Run state is exposed via `GET /api/v1/watering/status`. PC pump/valve behavior
  stays in the hydraulic sim (D2: no `irr_pc_t` core on the bus yet).

### Gate verification

- `cmake --preset sim && cmake --build --preset sim` clean; `ctest` 154/154.
- `cmake --preset target && cmake --build --preset target` clean; no
  `Rs485Network`/`applyOpen`/`syncWatering`/`stepWatering`/`handle_network`/
  `handle_telemetry_devices`/`handle_config_vc`/`handle_history_usage`/
  `handle_maintenance`/`read_watering_status` symbols in any target ELF
  (all new code is `irr_sim`/`irr_sim_api`/`wc_api.c`/`webui`, host-only).

### Deviations

- D5 fallback (sequential addresses + role reported) instead of role ranges:
  the D5 ranges (`VC 0x10..0x2F`) exceed `IRR_BUS_MAX_NODES` (32) and would
  regress the S06 discovery tests; the fallback is explicitly sanctioned by the
  plan.
- "unknown serial → 404" for `/config/vc` is enforced only when a world source
  is registered (a "known" serial requires a discovered inventory); the no-source
  round-trip test exercises upsert + validation instead.
- D6 tank fullness stays sourced from `topo.wc.tank_*_ml` (per the plan's
  default); the raw PC `LEVEL` sensor remains a follow-up.

---

## S31 — RS-485 Node Runtime (decode → dispatch → step → encode)
### Requirements: COM-T-008, COM-T-009

Implements `plans/rs485-runtime-plan.md` Phase A plus the target-portability
slice of Phase B. The goal is one portable C11 on-wire loop shared verbatim by
the firmware and the simulator, replacing the sim's hand-rolled VC dispatch and
giving `main.c` a real command loop to grow into.

### Changes

- `hal/include/byte_link.h` — `irr_byte_link_t` seam (`tx`/`rx_available`/
  `rx_read`/`idle`): the only hardware-dependent thing the runtime touches.
- `shared/comm/stream_parser.{h,c}` — incremental byte-stream framer. Link
  frames carry no length field, so the inter-frame idle gap is the delimiter;
  a partial frame times out and resyncs (CRC/overflow), emitting a decoded
  `irr_link_frame_t` or an error.
- `shared/comm/node_runtime.{h,c}` — `irr_node_t`: drain RX → parser → address
  filter (`irr_link_frame_is_for`) → `apply` callback → pack/queue response →
  TX on idle. Controller-agnostic (the `apply` callback bridges to a core).
- `shared/comm/master_runtime.{h,c}` — `irr_master_t`: encode/queue a command
  frame with session/sequence (`irr_master_send`/`irr_master_send_msg`), and
  drain RX into a decoded response message (the bus-owner side of the loop).
- `shared/comm/message.h` + `codec.c` — PC command catalog added:
  `IRR_MSG_PC_START` (valve/volume/deadline/permit), `IRR_MSG_PC_STOP`,
  `IRR_MSG_PC_RENEW`, `IRR_MSG_PC_STATUS` + `IRR_MSG_PC_STATUS_ACK`
  (state/fault/dose_complete), all within the 32-byte codec budget.
- `shared/comm/bus_byte_link.{h,c}` — `irr_byte_link_t` over the virtual
  `irr_bus_t` (sim/host); passive, so the engine drives `irr_bus_step()`.
- `controllers/vc/vc_node.{h,c}` — VC dispatch binding (`irr_vc_node_apply`):
  HELLO→HELLO_ACK(serial,role), OPEN/CLOSE→`irr_vc_command`, STATUS→
  STATUS_ACK(open). Added to `irr_vc`.
- `controllers/pc/pc_node.{h,c}` — PC dispatch binding (`irr_pc_node_apply`):
  HELLO→HELLO_ACK(role=PC), PC_START→`irr_pc_start`, PC_STOP→`irr_pc_stop`,
  PC_RENEW→`irr_pc_renew`, PC_STATUS→PC_STATUS_ACK. Added to `irr_pc`.
- `hal/include/uart_driver.h` + `hal/mcu/uart_byte_link.{h,c}` — the UART/RS-485
  driver seam (`set_de`/`tx_busy`/`tx_byte`/`rx`) and a byte-link adapter over it
  (asserts DE on TX, idle = not transmitting).
- `third_party/stm32g0/` — vendored STM32G0 LL (usart/gpio/rcc/bus/dma/pwr/utils)
  + CMSIS device/core headers, wired into the STM32 firmware targets and
  compiled for Cortex-M0+.
- `hal/mcu/stm32g0/uart_driver_stm32g0.c` — real (polling, LL-only) RS-485 driver
  over `irr_uart_driver_t`, pin-muxed from `requirements/input_documents/` (PC: USART1
  PA9/PA10/PA12; VC: USART1 PA2/PA3/PA1), selected per-target via
  `IRR_RS485_PINMAP_PC`/`IRR_RS485_PINMAP_VC`; strong `irr_platform_uart_driver()`.
  Not hardware-verified.
- `controllers/pc/main.c`, `controllers/vc/main.c` — the task now runs the real
  loop when a driver is present: `irr_node_tick()` → `irr_pc_step()`/`irr_vc_step()`
  every 1 ms; `pc_node.c`/`vc_node.c`/`uart_byte_link.c`/`uart_driver_stm32g0.c`
  are compiled into the target images.
- `sim/world/rs485_network.cpp` — VC nodes now run through `node_runtime` and
  the master through `master_runtime` over `irr_bus_t`; the hand-rolled
  `sendCommand` decode/dispatch is removed. Discovery (trie) and `applyOpen`/
  `applyClose` semantics are unchanged.
- `hal/mcu/node_exercise.h` — `irr_node_runtime_selfcheck()` drives one node
  against a scripted in-memory byte link; wired into the four target `main.c`
  files so the runtime is linked and measured. `stream_parser.c`/`node_runtime.c`
  added to every firmware target.
- `controllers/wc/ccu/ccu_runtime.{h,cpp}` + `controllers/wc/ccu/main.c` — the
  portable CCU main cycle: `CcuRuntime` owns commissioning + device supervisor +
  watering coordinator + watering loop + boot-integrity checks; `ccu_main_task`
  now ticks it every 1 ms via a dual C/C++ bridge (`irr_ccu_runtime_tick`). The
  RS-485 bus master, HTTP/SSE server and PSU UART remain separate hardware-bound
  tasks.

### Tests

- `tests/unit/test_node_runtime.c` — one VC node over `irr_bus_t`: HELLO→
  HELLO_ACK, OPEN→STATUS(open)→CLOSE→STATUS(closed), foreign-address ignored.
- `tests/unit/test_rs485_runtime.c` — master + 4 VC nodes over `irr_bus_t`:
  unicast addressing, STATUS/STATUS_ACK round-trip, corruption → resync.
- `tests/unit/test_pc_node.c` — master + 1 PC node over `irr_bus_t`:
  HELLO_ACK(role=PC), PC_START→PRIMING, PC_STATUS→STATUS_ACK, PC_STOP→COASTING.
- `tests/unit/test_uart_byte_link.c` — a node over `uart_byte_link` + a mock
  UART driver: HELLO→HELLO_ACK with DE asserted, and NULL-driver safety.
- `tests/unit/test_ccu_runtime.cpp` — `CcuRuntime` boot readiness and a
  manual-delivery step producing the `VcOpen` command.

### Gate verification

- Host non-scenario suite 58/58 (49 unit + 5 integration + 4 rtos).
- Firmware cross-build + size gate clean: node runtime + stream parser + uart
  byte-link + role bindings + the STM32G0 polling driver + the CCU runtime now
  link into all four images (vc 11464 B flash 80% / 4956 B RAM 60.5%; headroom
  ≥ 39%; wc_ccu 308408 B flash / 278300 B RAM).

### Deviations / deferred

- The STM32G0 driver is a minimal polling USART (no DMA/ISR, HSI16 clock, no PLL);
  on-wire verification and DE-turnaround timing measurement remain hardware
  bring-up. It is real register code, not a fabricated-passing stub.
- The CCU bus master (discovery + poll over RS-485), the lwIP HTTP/SSE binding,
  the PSU UART and the storage worker are not yet created as tasks; `ccu_main_task`
  ticks the runtime with no bus feedback and applies no command on target.
- PC pump/valve behavior stays in the hydraulic sim (D2: no `irr_pc_t` core on
  the `irr_bus_t` yet); the sim drives VCs over the virtual bus via `node_runtime`.
- The per-peer retry/dedupe supervisor (`irr_link_t`) is still applied by the
  caller (CCU coordinator), not baked into `master_runtime`.

---

## S32 — Host CCU harness: hardware → host substitutes
### Requirements: SIM-T-009

Implements `plans/host-ccu-harness-plan.md`. The CCU application now runs on the
host with portable substitutes for every peripheral, so the full watering +
diagnostics + persistence cycle is testable (and speed-runnable) without
silicon.

### Changes

- `hal/include/hal.h` — portable HAL seam: `irr_hal_now_us()` (sim time on host,
  SysTick/RTC on target) and `irr_hal_tick_interval_us()` (1 ms beat).
- `hal/host/hal_host.{h,c}` — host clock/timer implementation: a settable
  virtual `now_us` and configurable beat interval (`irr_hal_host_set_now`).
- `hal/host/file_media.{h,c}` — "files instead of flash": wraps an `irr_media_t`
  (backing buffer owned by the caller) with POSIX load/save, so the WC
  config/history/update backing can survive process restart.
- `sim/api/sim_api.{h,cpp}` — `irr_sim_api_set_speed(double)` and
  `irr_sim_api_now_us()` accessors (the speed field already existed behind the
  `/api/v1/control` JSON route).
- `apps/sim_wc_server.cpp` — `--speed <n>` CLI preset (x1/x2/x10) applied at
  startup; the same multiplier is also settable at runtime via
  `POST /api/v1/control {"action":"speed","speed":<n*1000>}`.

### Tests

- `tests/unit/test_file_media.c` — file save/load round-trip, missing-file,
  truncated-file (torn image) handling.
- `tests/unit/test_sim_speed.cpp` — tick advances `now_us` by `step_dt_us * speed`
  (x10 == 10·x1) and a zero/negative multiplier is rejected.

### Gate verification

- Host non-scenario suite 60/60 (51 unit + 5 integration + 4 rtos).
- Firmware cross-build + size gate unchanged (all new code is host-only and not
  linked into the four MCU images).

### Deviations / deferred

- The host CCU "harness" is the existing `sim_wc_server` (real HTTP + virtual
  RS-485 bus + watering loop + speed); it is now extended with the `--speed`
  preset and a file-backed storage primitive, but the WC `config_store`/`history`
  backing is not yet wired to `file_media` (still the in-memory `g_wc.backing`) —
  wiring persistence across restart is the next step.
- Real WiFi/cyw43, PSU UART, and MCU flash remain hardware bring-up.

---

## S33 — CCU integration: full dose cycle + persistence + target bus master
### Requirements: —

Closes the "logic yes, integration no" gap from S32: the watering coordinator's
commands are now actually applied and its feedback actually collected.

### Host integration (the testable core)

- `sim/world/rs485_network.{h,cpp}` — PCs now run their real `irr_pc_t` core on
  the virtual bus (like VCs), with a deterministic peripheral projection
  (pressure/flow/tank/pulses). Added `applyPcStart/Stop/Renew`, `pcFeedback`
  (terminal / dose-complete / dose-ul) and `vcMoisturePct`.
- `sim/api/sim_api.cpp:stepWatering` — dispatches **all** `WcCmdKind`s (was only
  VcOpen/VcClose; PcStart/PcStop/PcRenew/VcRenew were dropped), fills the full
  coordinator `Feedback` (VC open/close from the bus, PC terminal/dose from the
  PC core), and passes real soil-moisture telemetry + a day index.
- Fixed a role-qualification bug: WC-side PC serials are `| 0x80000000`, so
  `Rs485Network::findPcBySerial` now matches either form (VCs were unaffected).
- `tests/integration/test_dose_cycle.c` — drives the sim until three 5 ml
  schedule doses complete end-to-end over the bus (VC open → PC start → deliver
  → PC stop → VC close → accounted 3×5000 ul) and every VC is closed again.

### Persistence (files instead of flash)

- `controllers/wc/api/wc_api.{h,c}` — `irr_wc_api_persist_load/save(path)`:
  load/save the whole durable backing (config slots + history + update stage)
  through `hal/host/file_media`, rebuilding the config-store/history/update
  views on load. `irr_wc_api` links `irr_hal_host_io`.
- `apps/sim_wc_server.cpp` — `--persist <path>` (load at startup, save on
  SIGINT/SIGTERM); the serve loop now ticks the sim on a 10 ms select timeout so
  the world advances in real time even with no clients (at `--speed N`, N×).
- `tests/unit/test_wc_persist.c` — save/load byte-identical round-trip and
  missing-file semantics.

### Target integration (compile/size-checked only)

- `controllers/wc/ccu/ccu_runtime.{h,cpp}` — C bridge extended with
  `irr_ccu_order_t` (the full PC delivery order), commissioning helpers
  (`add_device`/`bind_destination`/`arm`/`note_link`), and `irr_ccu_runtime_tick`
  now outputs the order for PC commands.
- `controllers/wc/ccu/main.c` — the CCU task now drives the portable
  `irr_master_t` over the UART byte-link: it collects `STATUS_ACK` /
  `PC_STATUS_ACK` into feedback, maps the returned command to wire frames, and
  records honest boot checks (identity pass; config-from-flash and on-wire
  address assignment still deferred). A provisional static inventory stands in
  until a SET_ADDRESS discovery protocol exists.
- `firmware/CMakeLists.txt` — `wc_ccu` now links `master_runtime.c` +
  `uart_byte_link.c`; size gate unchanged (7 % flash / 53 % RAM).

### Gate verification

- Host non-scenario suite 62/62 (52 unit + 6 integration + 4 rtos).
- Firmware cross-build + size gate clean (wc_ccu 309432 B flash).

### Still deferred (documented, hardware/protocol-bound)

- Pico SDK UART driver for the CCU (`irr_platform_uart_driver()` returns NULL).
- On-wire SET_ADDRESS / discovery address assignment (message catalog gap).
- Config load from flash and WiFi/lwIP/HTTP bind on target.

---

## S34 — Integrate unwired modules (host clock + moisture campaign)
### Requirements: —

Implements `plans/integrate-unwired-modules.md`: wires two audited-but-dormant
pieces into the real path; the rest are documented as deferred with concrete
blockers (see plan).

### Phase 1 — host clock seam

- `sim/api/sim_api.cpp` — the sim now drives `irr_hal_host_set_now(g_sim.now_us)`
  each tick and `irr_hal_host_set_tick_interval(g_sim.step_dt_us)` at init, so
  `irr_hal_now_us()` / `irr_hal_tick_interval_us()` are a live second view of the
  sim clock (previously dead).
- `sim/CMakeLists.txt` — `irr_sim_api` links `irr_hal_host_io`.
- `tests/unit/test_hal_clock.c` — `irr_hal_now_us()` tracks `irr_sim_api_now_us()`
  and scales with `--speed`.

### Phase 2 — moisture campaign through the sim

- `controllers/wc/api/wc_api.h/.c` — `irr_wc_watering_cfg_t` gains
  `moisture_enabled` + `humidity_target_pct`; the model seeds `moisture_enabled
  = false`, `irr_wc_api_get_watering_cfg` copies both, and `/api/v1/config/watering`
  GET/POST round-trip `"moisture_enabled"`.
- `sim/api/sim_api.cpp` — `syncWatering` folds the new fields into its
  fingerprint and, when enabled, fills each entry's `irr_moisture_config_t`
  (dose = portion×1000 ul, dry = target−10%, wet = target, soak 30 min, daily cap
  4×dose); `stepWatering` converts VC moisture percent → permille (the campaign's
  units) and provides a reading even while idle (first discovered VC).
- `tests/integration/test_moisture_dose.c` — a dry VC (30% < 50% dry) triggers a
  moisture release and a delivered dose.

### Deferred (documented in the plan, not faked)

Telemetry wire path, `irr_link_t` supervisor, on-wire discovery/address-assignment,
PSU loop, check-run/storage on target, and the vestigial `host_adapter` /
`codec_json` / `wire_budget` modules.

### Gate verification

- Host non-scenario suite 64/64 (53 unit + 7 integration + 4 rtos).
- Firmware cross-build + size gate clean (wc_ccu unchanged 309432 B).

---

## S35 — Finish integrating the unwired modules
### Requirements: —

Completes `plans/integrate-unwired-modules.md` (all remaining items).

### Telemetry wire path (tested)

- `controllers/vc/vc_node.{h,c}` — `irr_vc_node_ctx_t` gains a live soil-moisture
  reading; `irr_vc_node_apply` answers `IRR_MSG_TELEMETRY` with a TELEMETRY
  response (device id + permille value + quality).
- `sim/world/rs485_network.{h,cpp}` — `vcMoisturePct` now reads moisture **over
  the wire** (`readTelemetry`: send TELEMETRY, drain the master RX), and the VC
  node context mirrors the sensor each beat.
- `tests/unit/test_rs485_runtime.c` — TELEMETRY request/response round-trip
  (30% → 300 permille, valid quality).

### SET_ADDRESS / discovery primitive (tested)

- `shared/comm/message.h` + `codec.c` — `IRR_MSG_SET_ADDRESS` / `IRR_MSG_SET_ADDRESS_ACK`
  with a 1-byte address payload.
- `shared/comm/node_runtime.{h,c}` — the runtime rebinds `node->addr` on
  SET_ADDRESS and invokes an optional transport rebind hook; `irr_node_set_rebind`.
- `shared/comm/bus_byte_link.{h,c}` — `irr_bus_byte_link_rebind` moves the link
  to the new bus slot.
- `tests/unit/test_rs485_runtime.c` — master sends SET_ADDRESS, the node rebinds
  and answers STATUS at the new address.

### Target firmware loops now run their controllers (compile-checked)

- `controllers/wc/psu/psu_runtime.h` + `psu_controller.cpp` — C bridge over the
  C++ `PsuController`; `psu/main.c` now resets and steps it each beat with
  sampled rail/battery/temperature inputs (was self-check + idle only).
- `controllers/pc/main.c` — instantiates and feeds `standalone`, `calibration`,
  `local_ui` and `maintenance` (fault reporting + dose consumption) in the loop.
- `controllers/wc/ccu/main.c` — `irr_platform_config_load()` seam drives boot
  check 2, and `irr_ccu_checkrun_mark_incomplete()` records an interrupted
  check-run on boot; `check_run_c_api.cpp` is now linked into `wc_ccu`.

### Vestigial code

- Removed `shared/comm/host_adapter.{h,c}` + `tests/unit/test_host_adapter.c`
  (redundant with `bus_byte_link`). `codec_json` and `wire_budget` remain as
  unit-tested utilities (the latter is used by the SC06 acceptance scenario).

### Still deferred (documented, hardware/protocol-bound)

- Full on-wire discovery sweep: SET_ADDRESS exists, but nodes need unique
  provisional boot addresses before a multi-drop discovery.
- `irr_link_t` retry supervisor in the CCU loop: the coordinator already
  re-emits unacknowledged commands, so a separate transport retry is redundant
  there (the supervisor remains used by the scenario runner).
- Pico SDK UART driver, config-from-flash, WiFi/lwIP/HTTP bind on target.

### Gate verification

- Host non-scenario suite 63/63 (52 unit + 7 integration + 4 rtos).
- Firmware cross-build + size gate clean (wc_ccu 309612 B; pc/vc/psu unchanged).

---

## S36 — Node identity from flash + on-wire discovery
### Requirements: COM-F-001, COM-T-010, VC-T-003

### Per-node RS-485 identity in local flash

- `shared/comm/node_identity.{h,c}` — fixed 16-byte record (magic + serial +
  role + address + CRC24) stored in a reserved NOR flash region; `make` /
  `valid` / `load` / `store`.
- `apps/node_id_builder.c` — host builder that writes the record into a flash
  image at a reserved offset (or prints it as hex); a fleet is programmed with
  unique addresses without recompiling.
- `hal/mcu/stm32g0/flash_identity_stm32g0.c` — read-only NOR media over the
  memory-mapped internal flash identity region (strong `irr_platform_flash_media`).
- `controllers/{pc,vc}/main.c` — boot resolves the identity: a valid flash
  record wins, else the compile-time constant (`*_DEFAULT_SERIAL` /
  `*_DEFAULT_ADDRESS`). Both targets now link `node_identity.c` (+ `media.c`
  for PC, which previously lacked it).
- `tests/unit/test_node_identity.c` — store/load round-trip, blank fallback,
  CRC corruption rejection.

### On-wire discovery (uses the unique flash addresses)

- `shared/comm/master_runtime.{h,c}` — `irr_master_receive_from` reports the
  frame source address so a master can learn a responder's bus address.
- `controllers/wc/ccu/ccu_runtime.{h,cpp}` — `irr_ccu_runtime_address(serial)`
  looks up a commissioned device's address.
- `controllers/wc/ccu/main.c` — replaces the provisional static inventory with
  a real HELLO discovery sweep: broadcast HELLO, collect HELLO_ACKs (serial +
  role + source address), commission each responder, and bind VCs to sequential
  destinations. Because nodes carry unique flash addresses, no SET_ADDRESS is
  needed at bring-up.

### Gate verification

- Host non-scenario suite 64/64 (53 unit + 7 integration + 4 rtos).
- Firmware gate clean: pc 14772 B (31%), vc 11744 B (81%), wc_ccu 309692 B (7%).

### Still hardware-bound (documented, not faked)

- Pico SDK UART driver (`irr_platform_uart_driver` weak → NULL on CCU), the
  STM flash *write* driver (the builder writes; firmware reads via memory map),
  config-from-flash (weak `irr_platform_config_load` seam), and WiFi/lwIP/HTTP
  bind on the RP2350 target.

---

## S37 — WebUI update: 9-section UI + per-zone irrigation + full control surface
### Requirements: UI-F-004, UI-F-005, UI-F-006, UI-F-007, UI-F-008, UI-F-009, UI-F-010, UI-F-011, UI-F-012, UI-F-013, WC-T-011

Implements `plans/1793046562332-webui-update-plan.md` (Phase 1–3). Supersedes the
S30 5-section UI and closes the `webui2.md` gaps against the per-zone irrigation
model (D9) and the WC/PC/VC control operations.

### Frontend (Phase 1)

- `webui/index.html` — 9-item nav (Dashboard · Control · Watering · Diagnostics ·
  Configuration · Maintenance · History · System Checks · Updates) + 4 new section
  containers + ordered `<script>` tags for the new section/component files.
- `webui/js/app.js` — registers `watering/maintenance/system-checks/updates`
  routes; header date/time boxes (`#header-date`/`#header-time`) alongside the
  footer.
- `webui/js/sections/watering.js` — watering mode/schedule/lane cards moved out of
  Configuration (Phase 1 built on the global config), plus per-zone irrigation
  cards + manual start/stop/abort.
- `webui/js/sections/maintenance.js` — tank status (`op`, `capacity_ul`,
  `available_ul`, `commissioned_ul`, `ready_for_power_off`, `empty_tank_fault`)
  + fill/blow-out/load, moved out of Control.
- `webui/js/sections/system-checks.js` — check-runs with Minimal/Medium/Maximum
  preset check-id lists (system.md §5 stage matrix).
- `webui/js/sections/updates.js` — role picker + file upload (CRC-32 content hash
  matching `shared/comm/hash.c`) + progress + activate.
- `webui/js/sections/control.js` — watering run state, pump selection
  (auto/main/reserve), PWR1/PWR2 power lines + ready-for-power-off.
- `webui/js/sections/diagnostics.js` — active-fault list grouped by controller
  (WC/PC/VC fault flags) + RS-485 network + exchange stats + error logs.
- `webui/js/sections/configuration.js` — network/per-VC/controller-settings.
- `webui/js/sections/dashboard.js` + `components/status-card.js` — overall
  OK/Wrn indicator + environmental gauges (pressure/lx/°C) from the first online
  VC + reserve gauge.
- `webui/js/sections/history.js` — watering-journal card (channel=watering).
- `webui/js/components/settings.js`, `zone-config.js` — controller settings +
  per-zone irrigation/zone-editing cards.
- `webui/js/i18n.js` — en/ru keys for all new sections/labels.
- `webui/style.css` — green accent for the Watering section + header boxes.

### Backend (Phase 2 + Phase 3 core)

- `controllers/wc/api/wc_api.h` — `irr_wc_vc_t`/`irr_wc_net_vc_t` gain the five
  VC fault flags (valve/pressure/temp/light/**moisture**); `irr_wc_pc_t` gains the
  six PC fault flags + `flow_ml_min`/`delivered_ml`/`pressure_in/out_pa`/
  `active_pump`/`pump_cycles`/`pump_runtime_s`; `irr_wc_topology_t` gains WC
  peripheral faults (config_flash/oled/buzzer) + exchange statistics
  (crc_errors/retries/last_valid_response_age_us); `irr_wc_world_t` gains
  pressure/active-pump. New world-source callbacks (`set_power`, `poweroff`,
  `set_pump_select`, `reset_stats`, `watering_cmd`, `zone_cmd`) + the
  `irr_wc_zone_cmd_t` zone-mutation command.
- `controllers/wc/api/wc_api.c` — new routes + handlers:
  - `GET/POST /config/settings` (D6): WC CCU/PSU tolerance/alarm/calibration +
    timing, with a persisted diagnostic-mode toggle in a second two-slot config
    store appended to the durable backing.
  - `GET/POST /config/zones`: per-zone irrigation list (`irrigation`) is
    field-additive to the legacy topology tree; POST subset-patches one zone.
  - `POST /config/zones/add|remove|retype` + `/config/zones/vc/replace|reassign`
    (D4): forwarded to the world model and resynced.
  - `POST /watering/start|stop|abort` (D3): optional `vc_serial`/`line_id` target,
    reconciled with the host `WateringLoop` supervisor.
  - `POST /control/pump/select`, `POST /control/power`, `POST /control/poweroff`,
    `POST /stats/reset`.
  - `/network` now emits `wc_faults`, per-node `fault_flags`, `stats`, and
    per-PC flow/pressure/pump resource state.
  - Per-zone store (`g_zones[36]`) + idempotent `zones_seed()` migration from the
    legacy `config/watering`/`config/lanes` (task #29) so the UI never shows empty
    config.
- `sim/world/topology.h` — `VcState.fault_moisture_sensor`; `PcState.fault_flow` +
  `active_pump` (serialized in `topology_io.cpp`, injectable via `/topology/vc|pc`).
- `sim/world/rs485_network.{h,cpp}` — `snapshot()` fills the new fault/flow/
  pressure/pump fields + exchange stats; runtime pump cycles/runtime, delivered
  volume, and CRC/retry counters are accumulated in `step()`; `resetStats()`.
  `/topology/vc` + `/topology/pc` now resync the network so injected faults are
  immediately visible to the WC.
- `sim/api/sim_api.{h,cpp}` + `apps/sim_wc_server.cpp` — the six new world-source
  callbacks (power, poweroff, pump-select, stats-reset, manual watering, zone
  mutation) wired through to `g_topo`/`g_network`/`g_watering`.
- `controllers/wc/ccu/watering_loop.h` — `kMaxEntries` 4 → 36 (32 VC + 4 VC-less
  lines, D9/D10); `wc_coordinator.cpp` handles `vc_serial == 0` (line-only)
  deliveries by skipping the VC open/lease/isolate phases.
- D7: `sim/api/sim_api.cpp` keeps a rolling per-VC sensor ring (`sample_sensors()`
  every simulated second) + `irr_sim_api_world_read_sensor_history`; `/history/
  telemetry` accepts `device`/`sensor` and buckets the ring.
- D11: `fault_flow`/`fault_pressure_diff` (leak → PRESS2 drop > 5% span) derive in
  `Rs485Network::step()`; `fault_moisture_timeout` tracked in `stepWatering`; all
  surface in `/network` fault_flags + set `degraded` + emit `EVENT` entries via
  `wc_log_fault_events` (pull-based onset diff).

### Gate verification

- `cmake --preset sim && cmake --build --preset sim` clean; `ctest` 165/165.
- `cmake --preset target && cmake --build --preset target` clean; no `Rs485Network`/
  new `handle_*`/`irr_sim_api_world_*`/`zone_*`/`g_zones`/`g_settings`/`resetStats`/
  `sample_sensors`/`wc_log_fault_events` symbols in any target ELF (all new code is
  `wc_api.c`/`irr_sim`/`irr_sim_api`/`webui`, host-only). `wc_ccu` 309828 B flash /
  286380 B RAM (54%, headroom 45%).
- New integration coverage: `test_wc_api.c` (config/settings round-trip +
  validation, config/zones irrigation, no-source 404s for forwarded routes) and
  `test_wc_sim_bridge.c` (settings, zone add/remove, manual watering, pump-select/
  power/stats-reset, network stats + injected moisture-sensor fault, sensor
  history, pressure-diff diagnostic, fault→event log). `test_dose_cycle.c` now
  covers the four-destination (3 VC lines + VC-less line 4) cycle.

### Deviations / deferred

- Per-zone irrigation is exposed on `GET/POST /config/zones` as a field-additive
  `irrigation` array alongside the legacy topology tree (rather than replacing the
  tree), so the existing `config/zones` consumers and the `configured` field stay
  byte-compatible.
- `/config/zones/retype` is a registered route but a no-op: the physical model has
  no network-type field to retype.
- `flow_ml_min`/`delivered_ml`/`pump_cycles`/`pump_runtime_s`/`PRESS1`/`PRESS2` are
  runtime-derived and live on the RS-485 `PcNode` (not the editable `PcState`);
  only `fault_flow`/`active_pump` are editable/serialized on `PcState`.
- D7 per-device/sensor telemetry history is implemented: the sim keeps a rolling
  per-VC sensor ring (`sample_sensors()` on every simulated second) and
  `GET /history/telemetry?device=&sensor=` buckets it via a new
  `read_sensor_history` world-source callback. The durable history ring remains
  the scalar channel (unchanged).
- D11 abnormal monitoring is implemented end-to-end: no-flow (`fault_flow`) and
  PRESS1/PRESS2 mutual-difference (`fault_pressure_diff`, > 5% span on leak) are
  derived per PC in `step()`; moisture-timeout (`fault_moisture_timeout`) is
  tracked in `stepWatering` against `max_duration_s`. All three surface in
  `/network` fault_flags, set `status.degraded`, and emit `EVENT` history entries
  on onset via a pull-based diff (`wc_log_fault_events`).
- D10 VC-less-line volume delivery is implemented: `syncWatering` adds a
  line-only `WateringEntry` (`vc_serial = 0`) for each empty line, and
  `WateringCoordinator` skips the VC open/lease/isolate phases for it, metering
  flow on the PC's own line valve. `test_dose_cycle` now accounts four
  destinations (3 VC lines + line 4).
- D12 `IRR_RECUR_MONTHLY` is still not wired: the host `WateringLoop` consumes the
  legacy global watering config for its schedule entries; the per-zone
  schedule (period/weekday_mask/interval/`interval_basis`) is stored and editable
  via `/config/zones` but not yet bound to a monthly recurrence.

---

## S38 — Single RS-485 bus, per-VC flower-valve watering, autonomous operation
### Requirements: WC-T-008

Hardens the watering model against the physical topology: all PCs and VCs share
one RS-485 interface, each VC is a flower-watering valve on its own hydraulic
line (independent of other VCs on the same or different lines), and watering runs
from the controller tick with no web client in the loop.

### Findings (no code, already correct)

- **One RS-485 bus**: `Rs485Network::resync()` puts the master, every PC and every
  VC on a single `bus_`; `controllers/wc/ccu/main.c` drives one `irr_master_t` on
  one UART. Discovery is role-aware over that single bus.
- **Autonomous watering**: on the CCU, `ccu_main_task` runs `irr_ccu_runtime_tick`
  on its own `for(;;)` beat (collect bus feedback → step the loop → apply the
  command) independent of HTTP; in the simulator, `irr_sim_api_tick` → `stepWatering`
  does the same. The web UI only configures/observes; nothing gates on a client.

### Changes

- **Per-VC watering**: `sim/api/sim_api.cpp` `syncWatering()` now commissions every
  discovered VC and binds each to a unique destination (0..N-1 in `net_vcs` order),
  then creates one `WateringEntry` per VC (previously one per line, first VC only —
  which dropped the second VC on a line and collided destinations). VC-less lines
  get one line-only entry per (PC, line), derived from `net_vcs` across all PCs.
- **Destination/valve decoupling**: `DeliveryRequest` and `WateringEntry` gain a
  `valve_index` (the PC's line outlet 0..3). The destination is now a pure watering
  target; the PC outlet comes from `valve_index`, not `destination - 1`. Updated
  `stepWatering`, `irr_ccu_runtime_tick`, and the manual-watering path to use it.
- **Multi-PC correctness**: entries reference the owning PC (`pc_id`), not always
  `pcs[0]`.
- **Capacity**: `kMaxDevices` 16 → 40 (32 VC + 4 PC + PSU on one inventory) and
  `kMaxDestinations` 32 → 36 (32 VC + 4 VC-less lines).

### Gate verification

- `cmake --preset sim` + build clean; `ctest` 165/165 (dose-cycle now expects five
  destinations — four VCs plus the VC-less line 4; schedule-open asserts five
  claimed schedules).
- `cmake --preset target` clean; no new host-only symbols; `wc_ccu` 309844 B flash
  / 287764 B RAM (54%, headroom 45%).

---

## S39 — Remaining implementation plan (Tasks 1–3, 6–12, 22–23, 25, 27)
### Requirements: COM-T-011, FLS-T-011, FLS-T-012, FLT-T-003, PC-T-007

Implements `plans/remaining-implementation-plan.md`. Host tasks are verified
end-to-end; firmware tasks are compile/size-gated with hardware gates recorded
in `docs/blocked-features.md`.

### Docs and WebUI (Task 27, 1)

- Extracted the WebUI update plan into `plans/1793046562332-webui-update-plan.md`
  and replaced the inline copy in `plans/irrigation-system-plan.md` with a
  pointer; `docs/GUIDE.md` now lists S01–S38 plus both new plan files.
- Extracted the host static-file handler into `apps/static_files.{h,c}` (same
  gzip-sibling + `..` guard), shared by `sim_wc_server` and the new
  `tests/integration/test_webui_serve.c`. The test builds a minified dist tree
  with `tools/minify.py`, checks the three representative files + `.gz`
  siblings, gzip serving, plain serving, and traversal 404. The plan status and
  build docs are reconciled.

### Watering/config model (Tasks 10–12, 25)

- `shared/control/scheduler.{h,c}`: `IRR_RECUR_MONTHLY`, `day_of_month`,
  `irr_days_in_month`; month-end clamping for days 29–31.
- `sim/api/sim_api.cpp`: per-zone schedules bind to `WateringLoop` entries when
  authored (`explicit_schedule`), with the legacy global schedule as fallback;
  the fingerprint covers the zone schedules. `/watering/status` exposes the
  bound plan (`recur`/`day_of_month`).
- `sim/world/topology.*` + `wc_api`: line `network_type` (line/trunk/pyramid),
  strict JSON round-trip, `POST /config/zones/retype` (int or string body),
  and `network_type` in the zone/line projections.
- `wc_api`: new two-slot zone region (`IRR_WC_API_ZONE_*`) with packed 44-byte
  records + CRC24; persisted after every zone mutation, loaded on init/persist
  load, and a valid region suppresses legacy seeding.
- `PcState.level_ml/level_valid` + PC `TELEMETRY`; `Rs485Network::readPcLevel`;
  `/telemetry/current` sources tank fullness from a valid LEVEL reading and
  reports `level_valid`, falling back to the WC tank model when stale.

### Communication checks and sim faults (Tasks 9, 8)

- Check `6` (`COMM_LOAD`) evaluates `irr_wire_budget_compute` for 32 VC at
  115200 and records `poll_cycle_us`/`lease_us`/`utilization_permille`; it fails
  at an unrealistic baud (2400) and the check-run list carries the numbers.
- `Rs485Network` gained per-node `DriverFaults`: RX overrun (real parser
  overflow + idle resync), DE turnaround delay, teardrop abort, and ADC latency
  (delayed/stale moisture). `POST /topology/driver-faults` toggles them.

### Storage and provisioning (Tasks 23, 22)

- `hal/host/sd_file_media.{h,c}` + a 144000-slot (100 days at 1/min) long-term
  history ring; every durable append writes the hot FRAM ring and the SD ring.
- `shared/net/http`: generic chunked begin/send/end; `/history/export` streams
  bounded pages from the SD ring (CSV/JSON) instead of building one buffer.
- `shared/control/provisioning.{h,c}`: bounded credential state machine,
  validation, AP/connected/fault status and URL display; `wc_api` persists
  SSID/passphrase in a two-slot NET region and serves
  `GET/POST /config/network` (passphrase never returned). Configuration and
  Dashboard render a URL/QR placeholder.

### Firmware (Tasks 2, 3, 6, 7)

- STM32G0 static allocation: `configSUPPORT_STATIC_ALLOCATION=1`,
  dynamic=0, heap=0, `heap_4.c` not linked, `hal/mcu/freertos/static_memory.c`
  provides idle/timer memory, and each app uses `xTaskCreateStatic` (256 words).
- Buffer budget documented in `docs/resource-budgets.md`; the STM32 LL UART is
  polled with no staging ring (`IRR_UART_RX_RING_BYTES=0`; 82 B minimum if an
  IRQ ring is added).
- PC audit removed `scheduler`, `moisture`, `standalone` and `calibration`
  (self-check-only); `vc` keeps `record`/`config_store` for its identity
  self-check (documented deferral).
- CCU Phase C: `hal/mcu/rp2350/uart_driver_pico.c` (UART1 GP8/GP9, DE GP7, IRQ
  RX ring) and the four-task set (bus master, HTTP, PSU, storage). HTTP/PSU/
  storage are explicit compile-level "not wired" tasks; no fabricated success.

### Gate verification

- `cmake --preset sim && cmake --build --preset sim` clean; firmware size gate
  clean: `pc` 11888/47104 B flash, 3324/8192 B RAM; `vc` 11280/14336, 3316/8192;
  `wc_psu` 8700/14336, 2828/8192; `wc_ccu` 310788/4 MiB, 288292/512 KiB
  (45% RAM headroom).
- `ctest --test-dir build/host` 169/169: 56 unit, 8 integration, 4 rtos, 101
  scenarios. New coverage: `test_webui_serve`, `test_rs485_driver_faults`,
  `test_provisioning`, `test_sd_history`, monthly scheduler tests, zone persist
  (torn write), level telemetry, retype, comm-load and streaming export.

### Deviations / deferred

- CCU HTTP/SSE, PSU UART protocol and durable storage stay "not wired" until
  WiFi credentials/pins/media are confirmed on silicon; the image compiles and
  passes the size gate.
- The host SD substitute is byte-addressable (`erase_size 1`); a real SD medium
  needs a block-aware history layer.
- `irr_wc_api` remains host-only (file media + 3.4 MiB SD backing), so the CCU
  does not link the product HTTP route table yet.

---

## Modernization Progress Audit (2026-11-04, In Progress)

### Scope and completion criteria

This entry concerns `plans/gpt_plan.md` (GP-01 through GP-40), not the earlier
S01-S39 milestones. The modernization plan is **not complete**. Earlier session
messages overstated task completion by equating new modules or individual fixes
with all of a GP task's integration and acceptance obligations. Those messages
are not release evidence.

The task-by-task audit and dependency-ordered execution plan are recorded in
`plans/gpt_remaining.md`. The originally reported 32/6/2 counts were inconsistent
with the table; the current counts and corrections are recorded in the
2026-11-05 entry above. No GP task is fully qualified against all acceptance
obligations.

At the initial audit, clock-authority and journal modules had unit coverage but
neither was integrated into the runtime. Subsequent increments integrated clock
authority and bounded journal-backed operation-ID allocation into the CCU path.
Direct coordinator/simulator paths without a store remain volatile. PC_START,
STOP, RENEW and status carry operation identity, but session fencing and observable
command results remain open. Firmware linking and resource checks are not
hardware qualification.

### Verified implementation increments

- Added portable operation/zone/measurement contracts and initial clock/journal
  modules, with unit tests. Their remaining integration work is explicitly open.
- Added a manual-abort stop/close progression and queue cancellation, boot-check
  readiness gating, PSU heartbeat-loss rail withdrawal, per-VC moisture lookup,
  terminal measured-dose retention and measured coordinator accounting. These
  fixes are not a complete arbiter or safety qualification.
- Added operation-aware PC START replay handling and clean-completion re-arm;
  carried the ID through the coordinator, codec, simulated bus and node binding.
  Codec version 2 explicitly rejects CRC-valid version-1 actuation frames because
  PC_START field meanings changed. Byte-exact codec and node-clock replay tests
  cover this boundary. All peers must use compatible firmware.
- Fixed recurrence closed-window recounting, backward-clock watermark rewind,
  overnight-window missed counting, fresh-init fabricated misses and counter
  overflow. Large-jump accounting and the full bounded-work contract remain open.
- Fixed static-asset truncation, history lookahead record loss, corrupt wrapped
  history ordering, JavaScript helper collisions, monthly-basis preservation and
  several API narrowing/SSE bounds. Full history snapshots, typed retention,
  browser acceptance and HTTP origin protection remain open.
- Added host file replacement using temporary files, file sync and rename, plus
  a default launch persistence path and periodic save. This is not proof that
  every acknowledged mutation survives a crash or that target media is wired.
- Expanded discovery capacity to 33 nodes and unbound/disarmed replaced device
  records. Full collision-safe replacement/provisioning remains open.
- Added initial shared-PC inhibition and plan-overflow reporting. Dependency
  scope, proof-before-clear and complete-plan admission remain open.

### Configuration-validation corrections from the audit

- `irr_revision_stage` now returns a boolean and rejects oversized, missing-data
  and invalid-arming input without mutating active or previously staged state.
  The previous truncation behaviour could commit a configuration different from
  the one supplied by the caller.
- Blob decoding validates its full input length before narrowing it to eight
  bits; a 261-byte input can no longer wrap its payload length to zero.
- Recovery and reconciliation reject unsupported configuration schema versions;
  an unknown schema cannot establish an armed state.
- Added regression tests for rejected-stage state preservation, no-commit after
  an invalid initial stage, length-wrap rejection and unsupported-schema recovery.
  The truncation, length-wrap and unknown-schema tests failed before their fixes.

### Commissioning and runtime containment corrections

- Target discovery no longer calls the arming API for HELLO responders. Inventory
  discovery and communication reachability are not authority to actuate.
- The C commissioning bridge rejects zero serials, unknown roles, master/broadcast
  addresses and addresses outside the declared 33-node downstream profile.
- Target receive handling now retains each frame's source address and applies a
  CcuRuntime source/role/phase filter before feeding status to the active delivery.
  Tests cover an unrelated VC, wrong device role, idle/wrong phase and reserved
  addresses. This is containment only: session, transaction and operation-tagged
  status correlation are still required by GP-13/GP-14/GP-16.
- Readiness failure during an active delivery now enters abort and continues to
  emit PC STOP and VC CLOSE until the available feedback confirms termination,
  while new loop admission stays gated. Previously the readiness gate swallowed
  all commands, including the stop/isolation progression. Its regression failed
  before the fix and passes afterward. Full bounded isolation remains open.

### Current verification

- `cmake --build build/host -j 2`: passes, including all four cross-compiled
  firmware images and their configured RAM/Flash gates.
- `ctest --test-dir build/host --output-on-failure --no-tests=error`: **174/174**
  registered tests pass (61 unit, 8 integration, 4 RTOS, 101 scenario). Individual
  Unity cases inside an executable are not additional CTest registrations.
- `git diff --check`: passes.
- No hardware qualification, complete modernization acceptance, commit or push
  is claimed. Subsequent increments must record their own evidence and preserve
  the distinction between implemented primitives and integrated product behaviour.

### Clock Authority Integration Increment

- CcuRuntime now owns the clock authority. Its step and C tick bridge no longer
  accept a caller-supplied calendar epoch/day index. Scheduled evaluation uses
  validated UTC plus the configured fixed offset; an unknown/expired clock does
  not evaluate calendar policy. Manual operations and active abort/stop/isolation
  still run with monotonic deadlines when calendar time is unavailable.
- Added explicit finite holdover/error limits. A clock without configured limits
  is unusable. Samples reject unknown sources, invalid Gregorian dates/times,
  non-UTC input offsets, invalid monotonic instants and excessive initial error,
  without mutating prior state. Fixed offsets are validated; updates through the
  runtime apply limits/offset atomically.
- Clock uncertainty now grows with overflow-safe, ceiling-rounded arithmetic,
  including fractional microseconds and extreme drift inputs. Local calendar
  conversion preserves milliseconds and rejects unrepresentable dates. Restart
  count saturates rather than wrapping.
- RP2350 uptime now comes from the Pico SDK's 64-bit monotonic hardware timer,
  not a raw 32-bit FreeRTOS tick count. Target code no longer divides uptime into
  a pretend calendar epoch. Clock/time/units sources are linked into the CCU image.
- Added C++ owner APIs and C bridge configuration/sync seams. No real RTC/NTP
  source or commissioned limits are fabricated: until those are supplied, target
  automatic calendar admission remains unavailable.
- Verification: 19 clock primitive cases and 11 CcuRuntime cases pass; the full
  172/172 registered CTest suite passes. All four firmware images/resource gates
  pass. CCU image: 313,044 B text and 288,852 B BSS; configured RAM gate reports
  44% headroom.
- Still open: durable boot/clock storage, real time-source binding, time-change
  event/history/UI integration, already-queued automatic-operation revalidation,
  monotonic/persistent moisture soak and consolidation of the separate host
  WateringRuntime. GP-06 and GP-19 are not declared complete.

### Media and Journal Durability Increment

- Added borrowed media backend callbacks for read/write/erase/sync, with bounds,
  alignment, argument validation and backend-error propagation. Existing array
  media remain explicit synchronous simulation models, not a physical durability
  guarantee. A missing backend sync operation returns unavailable, not success.
- Added one-shot sync fault injection alongside the existing offset and torn-write
  injection. Unconfigured or missing-backing media cannot claim a successful sync.
- Journal initialization no longer authorizes writing at offset zero. Clean
  recovery is required first, including ordered record sequences and validation
  of the complete erased tail. Recovery exposes ready/status separately from its
  valid-prefix count, so zero records cannot be mistaken for a successful empty
  recovery after an I/O failure.
- Append publishes a record sequence only after write, sync and byte-exact
  readback. Ambiguous I/O/readback failure fences that instance; recovery retains
  a complete unacknowledged record if it survived. Failed sync is tested both
  when bytes persisted and when they did not.
- Corrupt/torn records no longer authorize overwriting the tail or reusing its
  sequence. A corrupt prefix or sparse non-erased tail remains fenced for explicit
  repair/generation handling. Byte-erasable geometry is required; the primitive
  refuses page/block erase geometry rather than erasing adjacent records.
- Added regression coverage for initialization overwrite, every torn-record byte
  boundary, failed sync/readback/recovery, duplicate sequences, sparse corruption,
  sequence exhaustion, missing sync and a backend that falsely acknowledges
  discarded writes. Record codec validation leaves output fields unchanged on
  failure. The original overwrite and torn-tail sequence-reuse regressions failed
  before their fixes.
- Added `hal/host/paged_file_media.*`: descriptor-backed logical byte media with
  no capacity-sized RAM mirror. Explicit creation uses exclusive create, bounded
  512-byte erased-fill chunks, file sync and parent-directory sync; existing
  images are never truncated on create collision. Reopen requires an exact-size
  regular file; close invalidates the embedded borrowed media context.
- Backend pread/pwrite/fsync retry interrupted system calls and reject short I/O.
  Journal append/close/reopen/recover is tested against actual temporary files,
  not just the array model. The existing WC history still uses its old RAM mirror;
  switching that owner and adding manifests remain separate integration work.
- Verification: 15 media cases, 15 journal cases (including a per-byte tear loop),
  and 9 paged-file cases pass. A clean cross-target rebuild followed by a clean
  host rebuild and the complete **173/173** CTest suite passed. All four firmware
  resource gates pass: PSU RAM headroom 65%, PC 58%, VC 59%, CCU 44%.
- Build caveat: generated dependencies and some SDK artifacts reported filesystem
  clock skew (up to about 84 seconds) even during clean rebuilding; an existing
  Pico SDK unused-parameter warning was also emitted. Sources were explicitly
  rebuilt and tests passed, but warning-free reproducible qualification is not
  claimed. No system clock or source timestamps were modified to hide this.
- These are storage primitives and barriers, not a completed operation store.
  Durable operation IDs/admission, ADMIT/DISPATCH_INTENT/result projection,
  manifests/generations/compaction, product storage routing and target media
  drivers remain open. GP-10, GP-11 and GP-18 are not declared complete.

---

## LAN Listen Increment (2026-11-07)

Implements `plans/lan-listen-plan.md`: allow the WC and simulator servers to be
reached from another device on the LAN instead of only `127.0.0.1`.

- `hal/host/socket.{h,c}`: added `irr_socket_listen_addr(port, bind_addr)`, which
  parses an IPv4 bind address with `inet_pton` and binds it (`127.0.0.1`,
  `0.0.0.0`, or a specific address); an invalid/NULL address returns
  `IRR_SOCKET_ERR`. `irr_socket_listen()` is now a `127.0.0.1` wrapper, so the
  seven existing test call sites keep their loopback behavior.
- `apps/sim_wc_server.cpp`: new `--bind <addr>` (default `127.0.0.1`) applied to
  both listeners; the failure message and startup banner report the bind address
  and note when it is `0.0.0.0`.
- `start.sh`: `BIND` (default `0.0.0.0`) passed as `--bind`; when not loopback,
  the host's primary IP (`hostname -I`) is printed with LAN URLs.
  `BIND=127.0.0.1 ./start.sh` restores local-only.
- Security posture unchanged: `shared/net/http.c:337` already enforces the
  mutation same-origin/`Host`/`Sec-Fetch-Site` checks, so a LAN bind does not
  reopen wildcard CORS. Trusted-Host/rebinding and session-token hardening remain
  GP-26 work; this is opt-in exposure, not authentication.
- Docs updated: `README.md` §4, `docs/GUIDE.md`, `docs/FILE-INDEX.md`, and the plan.

Verification:

- `cmake --build build/host --parallel`: passes, including the four cross-compiled
  firmware images and their RAM/Flash size gates.
- `ctest --test-dir build/host --output-on-failure --no-tests=error`: 185/185
  pass. One fixed-port integration test (`test_wc_api`) flaked on the first run and
  passed on rerun and in the subsequent full run.
- Smoke: `--bind not-an-ip` exits 1 with a clear message; `--bind 0.0.0.0` answers
  HTTP `200` for `/api/v1/status` and `/api/v1/world` on both `127.0.0.1` and the
  host LAN IP; `start.sh` passes a shell syntax check.

## Firmware Size Gate Freshness (2026-11-08)
### Requirements: SYS-T-017

The sim build already reconfigured and incrementally rebuilt `build/target`, but
the summary trusted whatever `*.size.json` files were present. A report could be
from a previous run, and Make's mtime-only detection can skip a changed source
whose timestamp is older than its object (restored files, clock skew). The gate
now proves that the numbers it prints belong to the current sources and ELFs.

- `cmake/firmware_inputs.cmake`: `irr_firmware_input_hash` SHA256s the target
  input set (controllers, shared/{comm,control,data}, hal/mcu, hal/include,
  firmware, toolchain/deps, vendored FreeRTOS/STM32G0, top-level build files)
  plus compiler path/version, build type, and Pico board. Pico SDK hashing is
  opt-in (`IRR_GATE_HASH_PICO_SDK`).
- `cmake/firmware_build.cmake`: computes the hash before touching the target
  tree; when it matches `last-build.hash` and every ELF/report is intact and
  carries the same hash, it skips configure and build entirely. Otherwise it
  configures once, checks the host/target hashes agree, rebuilds with
  `--clean-first`, and writes the state only after success.
- `firmware/CMakeLists.txt`: computes the hash, writes
  `build/target/firmware/gate-manifest.cmake` (hash, size tool, expected
  targets, ELF dir), and passes `INPUT_HASH` to both gate invocations.
- `cmake/size_check.cmake`: embeds `input_hash`, `elf`, `flash_reserve`, and
  `ram_headroom_min_pct` in the report.
- `cmake/size_summary.cmake`: loads the manifest, then for each expected target
  rejects a hash mismatch, a report older than its ELF, a missing/unknown
  report, and any numbers that disagree with a fresh `arm-none-eabi-size`
  measurement; it re-applies the overflow/headroom rules and prints only
  recomputed values.
- `CMakeLists.txt`: missing `arm-none-eabi-gcc` with `IRR_BUILD_TARGET=ON` is
  now a configure error. `size-summary` deliberately does **not** depend on
  `firmware`: it verifies and fails on stale data instead of triggering a
  second target build (previously the summary dependency made `./rebuild.sh`
  run the firmware target twice, and each invocation configured the target
  twice in this clock-skewed environment: 4 Pico SDK configure runs for 2 build
  steps).
- `tests/CMakeLists.txt`: `firmware_size_reports` (label `gate`) runs the same
  verifier, so `ctest` alone covers the gate.
- `rebuild.sh`: accepts `--cold` (deletes `build/host` and `build/target`) and
  runs the summary via `cmake -P cmake/size_summary.cmake` instead of the
  `size-summary` build target, so printing the report does not trigger a host
  build-system reconfigure.
- Docs: `docs/BUILD.md`, `docs/ARCHITECTURE.md`, `docs/FILE-INDEX.md`,
  `README.md`, `plans/firmware-gate-freshness-plan.md`.

Verification:

- Warm no-op: one `firmware` target invocation, `up to date; skipping
  configure/build`, 0 target configures, 0 relinks, 0 gate runs, summary
  `verified 4/4 targets`.
- `--target size-summary` alone: prints the verified summary with 0 firmware
  target/configure/build lines.
- Shared-source change (comment in `shared/comm/codec.c`): hash changed,
  configure + clean rebuild, 4 relinks + 4 `size_check` runs, summary verified
  with the new hash; restoring the file returned to the original hash/values.
- Deleted report (`vc.size.json`): the next build detected it and rebuilt clean,
  regenerating all four reports.
- mtime-skew simulation (content change, source mtime set to 2020): hash change
  forced `--clean-first`; the codec object was recompiled and the gate ran for
  all four targets, proving a stale object cannot survive an input edit.
- Negative tests against the verifier: wrong `input_hash` → `STALE`; modified
  `ram_used` → `FAIL (report does not match the ELF)`; report older than the ELF
  → `STALE`; deleted `vc.size.json` → summary `FAIL (report missing)`; unknown
  `ghost.size.json` → `FAIL (report for unknown target)`; each exit 1.
- `./rebuild.sh`: 186/186 tests pass, summary `verified 4/4 targets`, exit 0.
- `./rebuild.sh --cold`: deletes both build trees, clean target rebuild, 186/186
  tests, verified summary, exit 0.

Redundancy optimization (same day, follow-up):

- Before: `./rebuild.sh` ran the `firmware` target twice (the ALL build plus
  `add_dependencies(size-summary firmware)`), and each invocation configured
  `build/target` twice in this clock-skewed tree (explicit configure, then
  `cmake --build`'s regeneration check) — 4 Pico SDK configure passes and 2
  build steps; the summary also paid a host build-system pass.
- After: `size-summary` has no `firmware` dependency; `firmware_build.cmake`
  hashes inputs first and skips the target tree entirely when unchanged;
  `rebuild.sh` calls `cmake -P cmake/size_summary.cmake` directly.
- Verified with a warm `./rebuild.sh`: 1 `firmware` target invocation, 0 target
  configures, 0 relinks, 1 summary verification, 186/186 tests, exit 0. A
  changed input still produces exactly one invocation with a clean rebuild, and
  a deleted/extra report is detected: missing ⇒ rebuild clean; extra ⇒ pruned.
