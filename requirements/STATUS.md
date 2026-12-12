# Requirements Status Index

Regenerated flat index. Columns: `ID | status | changed | verify | task`.
Regenerate after every requirement edit (see `README.md`).
`GS-xx` links open the legacy scenario in [LEGACY-REFERENCES.md](LEGACY-REFERENCES.md); `GP-xx` links open the owning task line in [../plans/gpt_plan.md](../plans/gpt_plan.md). Keep this link format when regenerating the index.

## MVP Execution Order (Updated 2026-12-06)

All outstanding UI features are the top execution priority, including product web,
fixed local display and simulator workbench UI. Implement their necessary safety,
service and hardware dependencies first when required; priority never bypasses a
safety, physical qualification or approval gate. Existing M/S/O requirement metadata
remains normative and is not changed by this execution order. Implemented slices
do not close broader requirements; inventory statuses remain source-derived.

### Current UI Plan (2026-12-06)

The current execution backlog is the detailed [UI implementation plan](../plans/ui-priority-plan.md),
reconciled to the approved seven screen drafts, UI-F-001 through UI-F-027,
UI-T-001 through UI-T-014 and UI-AC-01 through UI-AC-24. Every implementation
work package has **P1 / first priority**, including integration, accessibility,
local-display obligations and UI-enabling service dependencies. P1 is execution
priority, not a change to normative M/S/O requirement metadata or existing evidence.
Follow the plan's dependency graph rather than treating P1 as permission to run
blocked mutations or hardware operations. The 2026-12-05 nine-section audit is
historical context; the current target is Home01 plus Control02, Status03, Cfg04,
Logs05, History06 and Debug07, with global STOP/ABORT_ALL as the only web stop.
Execution has begun with the partial baseline recorded in the UI plan. No package
acceptance or requirement completion is claimed; partial delivery is explicitly
partial. The plan contains **31 P1 work packages (WUI-01 through WUI-31)**, a
per-package dependency/exit contract, verified code and regression-suite map, all
41 UI-F/UI-T requirement owners, all 24 acceptance-case owners and
implementation-time commands. Its [task register](../plans/ui-priority-plan.md#p1-task-register)
is the current execution order; legacy GP links in the generated inventory remain
traceability, not competing execution instructions.

The [task register](../plans/ui-priority-plan.md#p1-task-register) is the source
for current package states. Previously recorded host and browser results are
historical, scoped evidence, not proof of package acceptance or physical safety.
The current working tree includes unfinished changes; recent source review found
additional host-verifiable OFF, scheduler, and evidence-presentation defects. The
physical and approval gates remain open independently of those software defects.
The completed batch entries that follow are historical records; their references
to "next" tasks or pauses describe their original execution, not current priority.
The 2026-12-05 initial safety and evidence slices are recorded in the UI plan;
they do not close the full UI plan or the associated requirement acceptance gates.

### Completed Batch: Link Loss, Pinned Pages And Diagnostic Lookup (2026-12-03)

Exactly three bounded software milestones; full requirement statuses, fixed
hardware, persistent formats, limits and PREF-01..03 remain unchanged.

| Order | Task | Value / Scope | State |
| --- | --- | --- | --- |
| 1 | Headless communication-loss fidelity | Commands/feedback respect device links; active SC074 proves reachable-PC stop, local VC lease expiry and no reconnect restart. WC-T-007/VC-T-001/SIM-T-010. | Verified software milestone |
| 2 | Content-pinned scalar pages | Strict bounded GET pages bind source/filter/logical retained content; changed snapshots reject without silently shifting cursors. FLS-T-007/UI-T-001. | Verified software milestone |
| 3 | Retained evidence in Diagnostics | Deliberate exact-ID GET lookup shares History validation; typed absence differs from storage unknown; no readiness or mutation implication. UI-F-008/UI-F-021/SYS-T-010. | Verified software milestone |

Werror219/219, ASan/UBSan215/215 (RTOS excluded), Node335/335 and clean Arm4/4
pass. Independent scoped review found no actionable defects. Firmware hash/totals
are unchanged; VC margin remains **80 B**. Native-browser, target HTTP/media/stack,
full shared-wire timing/fidelity, physical isolation and complete-history
qualification remain open. See `../docs/implementing.md` for evidence and limits.

### Completed Batch: Pressure And History Evidence (2026-12-03)

Exactly three bounded software milestones; full requirement statuses, fixed
hardware, persistent formats, limits and PREF-01..03 remain unchanged.

| Order | Task | Value / Scope | State |
| --- | --- | --- | --- |
| 1 | Model-only VC pressure boundary | Product snapshots/history no longer manufacture VC pressure measurements; supported sensors and labelled workbench model truth remain. SIM-F-010/SIM-T-012. | Verified software milestone |
| 2 | Qualified retained scalar export | Separate strict-range JSON endpoint, physical-slot scan, explicit gaps/evictions/unknown-time/validity and incomplete coverage. FLS-T-007/UI-T-001. | Verified software milestone |
| 3 | Recorded operation evidence | Exact rejection/revision/isolation in recent/retained views and CSV/JSON; no invented closure or zero-volume evidence. SYS-T-010/UI-F-021. | Verified software milestone |

Werror219/219, ASan/UBSan215/215 (RTOS excluded), Node324/324 and clean Arm4/4
pass. Independent scoped review found no actionable defects. Firmware totals and
input hash are unchanged; VC margin remains **80 B**. Full merged history,
target HTTP/media, physical sensor/isolation/timing and native-browser qualification
remain open. See `../docs/implementing.md` for evidence and coverage limits.

### Completed Batch: Live FIFO And Queued Cancellation (2026-12-02)

Exactly three software features; full requirement statuses, hardware, formats,
limits and unapproved PREF-01..03 remain unchanged.

| Order | Task | Value / Scope | State |
| --- | --- | --- | --- |
| 1 | Ordered live delivery FIFO | Pure bounded coordinator order; active separate; waiting/live capacities distinct. SYS-T-002; GP-18/29. | Verified software milestone |
| 2 | Original deadline/window evidence | Fixed observation, explicit monotonic/local-calendar domains, no fabricated ETA/countdown. UI-F-018; GP-25. | Verified software milestone |
| 3 | Deliberate queued-only cancellation | Authority/media/ledger-bound atomic cancellation, one release, no active STOP fallback or automatic replay. FLS-T-014; GP-18/25/29. | Verified software milestone |

Werror218/218, ASan/UBSan214/214 (RTOS excluded), Node320/320 and clean Arm4/4
pass. Both independent UI-review findings have regression coverage. Actual HTTP
verifies FIFO, middle/tail cancellation, single release and promoted-ID refusal.
VC flash headroom remains **80 B**. Native-browser/mobile/offline, target HTTP/media,
physical isolation/metering/timing and persistent authenticated authority remain
qualification gates. See `../docs/implementing.md` for evidence and limitations.

### Completed Batch: Policy Inspection And Retained Lookup (2026-12-01)

Exactly three new read-only service/UI features. Hardware, full statuses, storage
formats and PREF-01..03 remain unchanged; inspection never grants permission.

| Order | Task | Value / Scope | State |
| --- | --- | --- | --- |
| 1 | Pure unsaved policy validation | Shared normalization/semantic checks, exact draft/CAS, first stable reason; no prepare/write/disarm/reservation. SYS-T-008/UI-F-007; GP-09/25. | Verified software milestone |
| 2 | Saved effective explanation | Same control projection, exact dose/basis, current field classifications; historical input presence unsupported. SYS-T-008/UI-F-007; GP-09/25. | Verified software milestone |
| 3 | Typed retained-ID lookup | Journal scan beyond RAM, absence distinct from failures, qualified read-only panel independent of recent export. SYS-T-010/UI-F-011; GP-27. | Verified software milestone |

Werror216/216, ASan/UBSan212/212 (RTOS excluded), Node289/289 and clean Arm4/4
pass; final JUnit has zero failures/skips. Actual HTTP active-work inspection and
retained readback pass. Independent backend/frontend reviews have no confirmed
material findings. VC headroom remains **80 B** under unchanged limits. All three
features and evidence are complete; no fourth batch started. Broader physical/
native-browser/provenance/archive gates stay explicit.
See `../docs/implementing.md`.

### Completed Batch: Manual FIFO And Replay Safety (2026-12-01)

Exactly three new software features, preserving hardware, limits and PREF-01..03.

| Order | Task | Value / Scope | State |
| --- | --- | --- | --- |
| 1 | Durable manual FIFO admission | Same arbiter/guards/reservations as automatic work, four total-live admissions including active, distinct queue-full response and truthful UI capacity. SYS-T-002; GP-18. | Verified software milestone |
| 2 | Prompt durable queued expiry | Active/idle sweep, exact deadline/window reason before removal, one-time reservation release and storage-failure stop/fence. SYS-T-002; GP-18. | Verified software milestone |
| 3 | Volatile PC accepted-result history | Eight-entry exact intent/source/session replay, no reapplication, protected STOP_ALL and metadata-aware wire binding. PC-T-005/COM-T-008; GP-14. | Verified software milestone |

Final Werror216/216, ASan/UBSan212/212 (RTOS excluded), Node219/219 and clean
Arm ELF4/4 pass; both final JUnit reports show zero failures/skips. Actual HTTP
verifies concurrent clients, queued STOP/crash classification and serial delivery
with shared settlement. Independent source review has no confirmed findings.
VC flash headroom is **80 B**, down from 144 B; no limit was relaxed. Full statuses
and physical/persistent-authority gates stay unchanged. All three features and
evidence are complete; no fourth batch started. See `../docs/implementing.md`.

### Completed Batch: Scoped Diagnostics And History Evidence (2026-12-01)

Exactly three new host/browser/service features; hardware and PREF-01..03 unchanged.

| Order | Task | Value / Scope | State |
| --- | --- | --- | --- |
| 1 | Scoped owner diagnostics | Configured-zone/revision-bound reasons and freshness, hidden-follow-up/disposal guards, independent optional data, GET only. UI-F-008; GP-25/29. | Verified software milestone |
| 2 | Snapshot-consistent owner export | Eight-record maximum CSV/JSON, exact values/unknowns/coverage, all pages validated before download. UI-F-011; GP-27/28. | Verified bounded software milestone |
| 3 | Range-correct usage | Strict UTC ranges, hot-only signed legacy scalars, unknown/invalid/gap coverage and guarded browser controls. UI-F-011/FLS-T-007; GP-28. | Verified software milestone |

Werror216/216, ASan/UBSan212/212 (RTOS excluded), Node214/214 and clean Arm4/4
pass; final JUnit has zero failures/skips. Full requirement statuses are unchanged;
native-browser/physical/full-journal/merged-history gates remain explicit. Both
confirmed review findings are fixed with regressions; no other material defects
were reported. All three features and evidence are complete; no fourth batch
started. See `../docs/implementing.md`.

### Completed Batch: Restart Safety And Live Truth (2026-12-01)

Exactly three features selected explicitly after Target Time And Evidence Safety.
Hardware and unapproved PREF-01..03 remain unchanged; host/model evidence does not
qualify physical recovery, unknown-water clearing or target media/clock behavior.

| Order | Task | MVP Value / Scope | State |
| --- | --- | --- | --- |
| 1 | Crash-safe explicit idle recovery | Distinct disabled audit checkpoint, strict prior-run identity, immutable retry, explicit fresh enable; two-phase configuration rebind and pristine policy bootstrap; wet uncertainty/revocation remain fenced. SYS-T-005; GP-11/18. | Verified host/model milestone |
| 2 | Restart-safe scheduled occurrence identity | Recurrence-bound durable claims, authoritative-window admission, legacy exclusions and reduced scan writes without replay. SYS-T-005; GP-07/11. | Verified software milestone |
| 3 | Truthful live status and reconnect | Full owner health, bounded freshness, independent telemetry quality, read-generation fences and sticky HTTP failures; no command replay. UI-T-008; GP-25/26/29. | Verified software milestone |

Final Werror **215/215**, ASan/UBSan **211/211** (RTOS excluded), Node **171/171**
and clean Arm ELF **4/4** pass; both JUnit reports have zero failures/skips. Actual
HTTP idle edit/crash/recover/retry/compact/restart and wet-refusal pass. Independent
final durability review reports no confirmed findings. VC headroom remains **144 B**
under unchanged limits. All three features and final evidence are complete; no
fourth batch started. Full requirement statuses and remaining qualification gates
are unchanged. See `../docs/implementing.md` and `../docs/resource-budgets.md`.

### Completed Batch: Target Time And Evidence Safety (2026-11-30)

Selected exactly three bounded features after Configuration Safety. Time rollover
can defeat expiry, unknown volume must not become intent or finite evidence, and
CRC integrity alone must not validate a reserved address or mismatched role.

| Order | Task | MVP Value / Scope | State |
| --- | --- | --- | --- |
| 1 | Rollover-safe PC/VC monotonic tick extension | High: leases/deadlines expire after 32-bit tick wrap, with exact-boundary and protective-command regressions. SYS-T-016; GP-14/16. | Verified software milestone |
| 2 | Known PC dose intent and nonsaturating evidence | High: zero/unknown targets are refused and arithmetic overflow cannot produce trustworthy completion. PC-T-004/011; GP-20. | Verified software milestone |
| 3 | Semantic address/identity/provisioning validation | High: reserved rebinds and invalid records/roles are refused; host inputs are validated before narrowing or image writes. COM-T-010; GP-17. | Verified software milestone |

Final Werror **213/213**, ASan+UBSan **209/209** (RTOS excluded), Node **142/142**
and reconfigured clean Arm ELF **4/4** pass. JUnit reports show zero failed/skipped
tests. Final-phase fixture fixes retain backpressure assertions, use ephemeral
ports and one owner thread, and bound test cleanup. Firmware limits remain
unchanged; VC now has **144 B** flash headroom. All three features and final
verification/evidence are complete; no fourth batch started. Physical qualification,
persistent boot authority and PREF-01..03 remain gated. See `../docs/implementing.md`.

### Completed Batch: Configuration Safety (2026-11-23)

Three selected GP-01/03/09 slices reject permanently infeasible saved policies,
prevent stale credential overwrites, and separate standalone program semantics
from readback equality. Hardware and unapproved PREF-01..03 remain unchanged.
Resumed under the latest explicit three-feature request; network completion now
includes committing the host snapshot before acknowledging a persistent write.

| Order | Task | MVP Value / Scope | State |
| --- | --- | --- | --- |
| 1 | Commissioned dose-budget cross-validation | High: effective multiplied dose must fit rolling cap and maximum usable tank, without treating transient inventory as configuration validity. | Verified software milestone |
| 2 | Network revision CAS and stale-editor protection | High: stale writes fail before mutation; persistent host success follows synchronous snapshot barriers, with uncertainty fencing. | Verified host milestone |
| 3 | Standalone semantic validation before authority | High: matching invalid readback or undefined mode cannot enable a program; no new target/boot authority implied. | Verified portable milestone |

Final Werror **212/212**, ASan+UBSan **208/208** (RTOS excluded), Node **142/142**
and reconfigured clean Arm ELF **4/4** pass. Actual successful network POST,
immediate SIGKILL and restart preserve the revision and secret; stale clearing
is refused. Hardware/budgets/full requirement statuses remain unchanged; VC flash
headroom stays **212 B**. Host process-crash evidence is not power-loss, target
storage, authentication or physical qualification. All three features complete;
no fourth feature/batch started. Evidence: `../docs/implementing.md`.

### Completed Batch: Node Command Safety (2026-11-23)

Selected three small safety features before further model/UI work: prevent a
reordered START from reviving a cancelled PC operation, reject invalid command
envelopes before dispatch, and distinguish exact PC retries from changed intent.
These are GP-13/14/16 contributions, not persistent-session or physical acceptance.

| Order | Task | MVP Value / Scope | State |
| --- | --- | --- | --- |
| 1 | PC idle STOP-before-START cancellation fence | High: a delayed identified START cannot defeat its earlier scoped STOP; no fabricated completion or rearm. | Verified software milestone |
| 2 | Node ingress source/token/direction/address policy | High: broadcast energizing commands, nonmaster sources and zero tokens never reach controller apply; protective broadcast has no ACK collision. | Verified software milestone |
| 3 | Immutable PC START and renewal retry intent | High: changed parameters are conflicts, not successful retries or lease extensions; renewal sequence cannot wrap. | Verified software milestone |

Hardware, firmware budgets and unapproved PREF-01..03 remain unchanged. Volatile
fences are not reboot authority; full node result caching remains separate.
Final Werror **211/211**, ASan+UBSan **207/207** (RTOS excluded), Node **137/137**
and clean reconfigured Arm ELF **4/4** pass. Twelve new Unity cases extend the
existing test executables; CTest registration count is unchanged. VC flash is
14124/14336 B, leaving **212 B**; PC context adds 24 B, with RAM3428/8192 B.
Full requirement statuses remain unchanged. Exactly three selected features are
complete; no further batch started. Evidence: `../docs/implementing.md`.

### Completed Batch: Requested Scenario Evidence (2026-11-22)

Selected after the verified master-safety boundary: replaced the endpoint that
ignored requests and ran a built-in reach check, without running a second model
against the live owner's process-global HAL state.

| Order | Task | MVP Value / Scope | State |
| --- | --- | --- | --- |
| 1 | Bounded validated scenario/config catalog with pinned content identity | High: identify the exact supported fixture, not an arbitrary request path or built-in substitute. GP-24; SIM-F-002. | Verified model-tool milestone |
| 2 | Isolated finite headless scenario jobs with status, cancellation and truthful results | High: no synchronous model execution or HAL replacement in the live owner; finite process/IO limits and explicit unknown progress. GP-24/31. | Verified model-tool milestone |
| 3 | Strict scenario job API and Simulator UI selection/readback | High: report actual fixture/verdict/coverage, not fake percentage or shared-owner qualification. GP-24/31/32. | Verified software milestone |

Use trusted registered fixtures only, no arbitrary YAML uploads or shell commands.
Jobs are isolated model evidence, not physical or live-owner acceptance and never
grant watering authority. No automatic stop/re-enable of watering or test rerun.
Opt-in is `--scenario-jobs` (`SCENARIO_JOBS=1` in the launcher); absent service is
unavailable, never a built-in substitute. Final Werror **211/211**, ASan+UBSan
**207/207** (RTOS excluded), Node **137/137** and clean Arm ELF **4/4** pass.
The original master batch AND these three additional steps are complete. Full
requirement statuses remain unchanged; **paused at the user-authorized boundary.**

### Completed Batch: Master Service Bounds And Token Fencing (2026-11-22)

These are the next feasible core-safety tasks before deployment qualification.

| Order | Task | MVP Value / Scope | State |
| --- | --- | --- | --- |
| 1 | Bound master and bus-service receive work, preserve partial frames and reject invalid transport counts | Critical: bounded software callbacks; physical callback timing remains unqualified. COM-T-018; GP-16/19. | Verified software milestone |
| 2 | Fence fresh master-token allocation at sequence exhaustion or invalid session | Critical: no zero/wrapped sequence is silently reused after successful or uncertain transmission. GP-13/14. | Verified software milestone |
| 3 | Propagate token unavailability as a latched service fault with cancellation evidence | Critical: queued work and stale ACKs cannot imply dispatch/completion; fatal producer failures revoke ownership without auto-reset. GP-14/16. | Verified software milestone |

No automatic session rotation, persistent boot authority, protocol retry guarantee,
driver timing or hydraulic proof is introduced. A context has at most **65,535**
fresh tokens; exhaustion fails closed and is a deployment/long-run limitation,
not automatic re-session permission. Final Werror **207/207**, ASan+UBSan
**203/203** (RTOS excluded), Node **125/125** and clean Arm ELF **4/4** pass.
Same-step dispatch-fault revocation is tested using the actual simulator producer.
Full requirement statuses remain unchanged. The user authorized three further
MVP steps after completing this batch; those will be selected separately.

### Completed Batch: Host Access And Ambiguous Requests (2026-11-16)

Selected as the next feasible safety work: existing loopback binding and mutation
Origin checks do not prevent trusted-Host/DNS-rebinding errors or unsafe retry
interpretation. No new watering or recovery permission is introduced.

| Order | Task | MVP Value / Scope | State |
| --- | --- | --- | --- |
| 1 | Bounded trusted-Host configuration and explicit LAN opt-in | Critical: configured DNS/IPv4 hosts, matching explicit listener ports, and early exposure-policy validation. Native bare-Host compatibility is not authentication. GP-26. | Verified host software milestone |
| 2 | Pre-dispatch authority/origin guard on both listeners | Critical: API reads, mutations and preflight reject foreign origins/metadata before owner callbacks; public landing navigation stays usable. GP-26; COM-T-013. | Verified host software milestone |
| 3 | Persistent ambiguity for retained START and qualified lost-ID readback | Critical: later transport or actor refusal cannot prove an earlier lost attempt never ran; exact identity/key/body and safety controls remain. UI-T-007; SYS-T-003. | Verified software milestone |

Trusted hosts and browser-origin checks are not authentication, TLS, session-token
authorization or Internet exposure protection. Non-browser clients can forge
headers. Target HTTP and physical qualification remain open.
Final Werror host **205/205**, ASan+UBSan **201/201** (RTOS excluded), Node
**125/125** including actual-server workflows, and clean Arm ELF gates **4/4**
pass. Launcher defaults, quoted argument inspection, LAN opt-in and pre-mutation
denials are exercised. No requirement statuses were promoted. **Paused.**

### Completed Batch: Retained Outcomes And History (2026-11-16)

Selected next because users need discoverable outcomes after reload/restart, not
legacy generic logs or a previously memorized operation ID. No wet authority changes.

| Order | Task | Scope / Dependencies | State |
| --- | --- | --- | --- |
| 1 | Pure bounded recent-operation projection over the existing owner store | Fixed result-slot window, deterministic ordering and content generation; no media writes or new history storage. GP-27/28. | Verified software milestone |
| 2 | Strict read-only paged operation-history API | Bind continuation to the current identity/projection generation; stale cursor conflicts, exact values and unknowns. Depends on task 1. GP-25/28. | Verified software milestone |
| 3 | Owner-backed history and shared-budget screen | Show actual operation outcomes and distinct requested/common-meter/estimated/uncertain values; explicit incomplete coverage and no synthetic per-plant receipts. Depends on task 2. GP-27/29. | Verified software milestone |

The recent projection is not a complete journal scan, lifetime history, civil-time
series, rollback proof or refill/recovery permission. Older records may remain in
the journal without appearing in this fixed window.
Final Werror host **203/203**, ASan+UBSan **199/199** (RTOS excluded), Node
**118/118** including the actual-server history workflow, and clean Arm ELF
gates **4/4** pass. SIGKILL/restart acceptance preserves uncertain outcomes and
rejects the old generation. No full requirement statuses were promoted. **Paused.**

### Completed Batch: Policy And Service Workflows (2026-11-16)

The next three MVP tasks prioritize usable automatic watering and truthful service
decisions over optional features. All reuse the existing owner and its guards.

| Order | Task | MVP Value / Dependencies | State |
| --- | --- | --- | --- |
| 1 | Structured OFF/schedule/moisture configuration with revision-pinned, owner-backed saved-policy preview | High: configure normal automatic watering without implementation JSON. Reuse existing single recurrence, CAS, clock and claim-aware scheduler. GP-07/08/25/29; UI-F-016. | Verified software milestone |
| 2 | Explicit clean-run browser lifecycle instead of unsupported owner-mode controls | High: deliberate clean-close/open, actual phase and refusal/readback; never automatic enable or revoked-run recovery. GP-25/29; UI-F-018/019. | Verified software milestone |
| 3 | Consistent owner control/events and read-only shared-ledger maintenance views | Critical: no fabricated ready status or second inventory; unsupported wet jobs remain refused. GP-12/25/29/30. | Verified software milestone |

No new fallback policy, automatic re-enable, hydraulic mode, physical calibration,
wet maintenance execution or persistent session authority is introduced. Preview
is not permission, and moisture windows are not scheduled doses.
Final Werror host **201/201**, ASan+UBSan **197/197** (RTOS excluded), Node
**103/103** across watering and service screens, and clean Arm ELF gates **4/4**
pass. Actual HTTP covers saved preview, shared budget, event/control projection and
wet-job refusal without ledger mutation. Browser/layout execution remains open.
Full requirement statuses remain unchanged. **Paused after this batch.**

### Completed Batch: Feedback, Validity And Readiness (2026-11-16)

Explicitly approved after research and scope reconciliation. Integrate existing
transaction and admission services rather than inventing a second authority.

| Order | Task | MVP Value / Dependencies | State |
| --- | --- | --- | --- |
| 1 | WC transaction dispatch and correlated PC/VC status, including simulator delivery feedback | Critical: lost communication cannot reveal private-node completion. Reuse the bounded bus service and previous command identities. COM-T-017/018; GP-14/16/19. | Verified software milestone |
| 2 | Current owner clock and truthful unsupported target measurements | Critical: validity and isolation must reflect evidence, not bring-up defaults. No RTC/NTP/ADC invention. GP-06/08/20/34. | Verified software milestone |
| 3 | Owner-derived global/per-zone readiness and actionable watering inhibits | High: explain why watering cannot start without bypassing admission; safety controls and retained identity remain accessible. Depends on tasks 1/2. WC-F-007; GP-03/19/21/25/29. | Verified software milestone |

No new wire formats, VC image expansion, automatic re-enable, physical sensor
qualification or persistent session authority is authorized by this batch.
Final Werror host **200/200**, ASan+UBSan **196/196** (RTOS excluded), and clean
Arm ELF gates **4/4** pass. Node readiness/intent tests **48/48** include the real
server; Playwright/browser execution remains unverified. Readiness deliberately
does not claim complete eligibility or permission. See `../docs/implementing.md`.
Full requirement statuses remain unchanged. **Paused after the approved trio.**

### Completed Batch: Node Safety And Wire Outcomes (2026-11-16)

Selected from the core-safety/deployment group below, after the previous host/UI
slice. These are the next three bounded MVP tasks, not three whole requirement
closures. Each is critical to unattended watering and precedes optional features.

| Order | Task | Requirement Slice | State |
| --- | --- | --- | --- |
| 1 | Bound node RX work, retain partial TX, and preserve protective STOP under response backpressure | COM-T-018; SYS-T-019/020; VC-T-007 | Verified portable software milestone |
| 2 | Operation-identified VC OPEN/CLOSE/RENEW with immutable local hard deadline and replay-safe renewal sequence | VC-T-007; COM-T-017 | Verified portable software milestone |
| 3 | Correlated PC/VC command acceptance/refusal, honest electrical status and matching WC/simulator producers | COM-T-017; VC-F-002/004; PC-T-005/007 | Verified portable/host-model milestone; target arbitration remains gated |

No persistent boot-session authority, measured target latency, mechanical valve
position or hydraulic isolation is inferred from these software tasks. The target
remains inhibited without qualified storage, drivers and a transaction arbiter.
Pause after these three tasks and their combined verification.

Final combined evidence: Werror host **199/199**, ASan+UBSan **195/195** (four
RTOS tests excluded), clean Arm build and current-source ELF resource gates
**4/4**. This also reverified the preceding clean-checkpoint and host/UI work,
including 37 Node watering cases with the real-server case enabled. Browser
Playwright execution remains unverified. VC application flash is 14060/14336 B,
only **276 B headroom**; no budget or hardware limit was relaxed. See
[`docs/implementing.md`](../docs/implementing.md) for contracts, fixes and gates.
Full-requirement statuses below remain unchanged. Batch complete; paused.

| Rank | Task / Requirement Links | User Value / Functional Significance / MVP Relevance | Depends On | Execution State |
| --- | --- | --- | --- | --- |
| 1 / P1 | All outstanding product web UI: UI-F-001..027 and UI-T-001..014 | First priority: approved screens01-07, secondary workflows, accessibility and evidence contracts | Dependency-ordered UI work packages, owner/service/security and qualification gates | All new packages planned in [UI plan](../plans/ui-priority-plan.md); existing implemented components retained |
| 1 / P1 | Fixed local UI: UI-F-024, UI-T-010; simulator workbench UI: SIM-F-012..015 and SIM-T-010..013 | First priority: local user workflows and separate, provenance-labelled test UI | Existing hardware and service contracts; simulator cannot imply physical qualification | Planned as WUI-29/WUI-31; see UI plan |
| 1 / P1 dependency | Safety, control, transport, storage and qualification work required for UI | First priority within the UI delivery chain; precedes each dependent feature | Applicable SYS/WC/PC/VC/COM/FLS requirements and physical gates | Planned as explicit UI-plan dependencies; never simulate permission |
| 3 | Remaining non-UI product and test work | Complete after UI-priority work, except dependencies above | Applicable subsystem requirements | Existing requirements and statuses retained |

All outstanding UI requirements and UI-specific work have rank 1, including
optional UI scope. Supporting non-UI work required to deliver them is executed as
a first-priority dependency in the same delivery chain; safety gates always take
precedence over scheduling. Non-UI work not required by that chain stays deferred.
Implemented and deprecated requirements are not reopened solely by priority;
any overclaimed status is audited against source evidence rather than silently
changed in the generated inventory. Blocked work and unapproved preferences retain
their gates. Historical batch limits do not constrain the current UI plan.

## Requirement Inventory

| ID | status | changed | verify | task |
| --- | --- | --- | --- | --- |
| [COM-F-001](comm/functional.md#L5) | planned | 2026-11-14 | SC01-SC12 · test_discovery (component references); COM-A04 (physical contention qualification pending) | — |
| [COM-F-002](comm/functional.md#L22) | planned | — | Planned acceptance COM-A01: disconnect, duplicate and replace nodes during idle and watering; verify distinct inventory states, retained historical binding, stale age and no uncommissioned actuation. | — |
| [COM-F-003](comm/functional.md#L34) | planned | — | Planned acceptance COM-A02: attach passive diagnostics during AUTO, attempt mutation without authority, and attempt simultaneous WC/diagnostic transmit; verify no duplicate start, no implicit mode change and an explicit refusal or authority conflict. | — |
| [COM-T-001](comm/technical.md#L5) | planned | — | [GS-03](LEGACY-REFERENCES.md#gs-03) | [GP-17](../plans/gpt_plan.md#L484) |
| [COM-T-002](comm/technical.md#L17) | planned | — | [GS-04](LEGACY-REFERENCES.md#gs-04) | [GP-17](../plans/gpt_plan.md#L484) |
| [COM-T-003](comm/technical.md#L29) | planned | — | [GS-08](LEGACY-REFERENCES.md#gs-08) | [GP-16](../plans/gpt_plan.md#L470) |
| [COM-T-004](comm/technical.md#L41) | planned | — | [GS-08](LEGACY-REFERENCES.md#gs-08) | [GP-15](../plans/gpt_plan.md#L457) |
| [COM-T-005](comm/technical.md#L53) | implemented | — | test_transport | — |
| [COM-T-006](comm/technical.md#L65) | implemented | — | test_codec | — |
| [COM-T-007](comm/technical.md#L77) | planned | 2026-11-14 | test_transport · test_discovery (component references); COM-A04 (physical contention qualification pending) | — |
| [COM-T-008](comm/technical.md#L93) | implemented | 2026-12-01 | test_node_runtime · test_pc_node · test_rs485_runtime (metadata/correlation milestone; physical UART/session qualification separate) | — |
| [COM-T-009](comm/technical.md#L111) | implemented | — | test_bus_service · test_pc_status_poll | — |
| [COM-T-010](comm/technical.md#L123) | implemented | 2026-11-23 | test_node_identity · test_node_runtime · test_node_id_builder | — |
| [COM-T-011](comm/technical.md#L137) | implemented | — | check 6 COMM_LOAD | — |
| [COM-T-012](comm/technical.md#L149) | implemented | — | test_http · test_wc_api | — |
| [COM-T-013](comm/technical.md#L161) | planned | — | [GS-40](LEGACY-REFERENCES.md#gs-40) | [GP-26](../plans/gpt_plan.md#L610) |
| [COM-T-014](comm/technical.md#L173) | planned | — | — | Task-3 |
| [COM-T-015](comm/technical.md#L185) | planned | — | Planned acceptance COM-A03: interface review plus host tests for CCU reset, PSU reset, stale heartbeat and unauthorized role commands; no response shall invent valid telemetry or energize an unauthorized output. | — |
| [COM-T-016](comm/technical.md#L197) | planned | — | Planned acceptance COM-A04: simultaneous default and maximum-node HELLO responses, identical address/serial, late reply, reboot mid-sweep and persistent contention; assert bounded termination, explicit unresolved nodes and no false complete inventory. | [GP-17](../plans/gpt_plan.md#L484) |
| [COM-T-017](comm/technical.md#L209) | planned | — | Planned acceptance COM-A05: host/target golden byte vectors and mixed-version/role tests; duplicate START/RENEW, stale STOP, CRC-valid legacy actuation and unsupported diagnostic requests shall yield no extra actuation and an explicit compatible result or safe rejection. | — |
| [COM-T-018](comm/technical.md#L221) | planned | — | Planned acceptance COM-A06: min/max and inconsistent profiles, saturated queues, lost responses and delayed service; measure bounded stop/freshness behavior against the selected profile, with target timing evidence required separately. | — |
| [FLS-F-001](flash-sim/functional.md#L5) | planned | — | Planned acceptance FLS-A01: save/reopen/snapshot/clone, reboot retaining bytes, explicit erase, import truncated/incompatible image and inspect a failed commit; verify distinct results and no implicit re-arm or secret export. | [GP-10](../plans/gpt_plan.md#L386) |
| [FLS-T-001](flash-sim/technical.md#L5) | implemented | — | S07 tear-matrix tests 0/4/8/12/16/18 | — |
| [FLS-T-002](flash-sim/technical.md#L17) | implemented | — | S07 reopen-from-medium test | — |
| [FLS-T-003](flash-sim/technical.md#L29) | planned | — | [GS-32](LEGACY-REFERENCES.md#gs-32) | [GP-09](../plans/gpt_plan.md#L372) |
| [FLS-T-004](flash-sim/technical.md#L41) | planned | — | [GS-33](LEGACY-REFERENCES.md#gs-33) | [GP-10](../plans/gpt_plan.md#L386) |
| [FLS-T-005](flash-sim/technical.md#L53) | implemented | 2026-11-15 | [GS-19](LEGACY-REFERENCES.md#gs-19); test_operation · test_operation_store · test_operation_compact · test_ccu_runtime · test_control_compaction_unit · test_control_compaction · test_host_owner_http | [GP-11](../plans/gpt_plan.md#L400) |
| [FLS-T-006](flash-sim/technical.md#L71) | planned | — | [GS-35](LEGACY-REFERENCES.md#gs-35) | [GP-27](../plans/gpt_plan.md#L623) |
| [FLS-T-007](flash-sim/technical.md#L83) | planned | 2026-12-03 | [GS-34](LEGACY-REFERENCES.md#gs-34)/[GS-35](LEGACY-REFERENCES.md#gs-35) (complete history qualification planned); test_wc_api (qualified scalar export and history-pages strict queries/exact filtered set/content-pin conflicts/holes and unknown evidence/wrapped maximum pages/already-pinned output) · test_browser_history (range/source/coverage and bounded owner snapshot export milestone) | [GP-28](../plans/gpt_plan.md#L637) |
| [FLS-T-008](flash-sim/technical.md#L124) | implemented | — | S15 wrap/SD-removal tests | — |
| [FLS-T-009](flash-sim/technical.md#L136) | implemented | — | config-service suite · manifest suite · region suite | — |
| [FLS-T-010](flash-sim/technical.md#L148) | implemented | — | operation-store suites · clock-store torn-position tests | — |
| [FLS-T-011](flash-sim/technical.md#L160) | implemented | — | test_sd_history | — |
| [FLS-T-012](flash-sim/technical.md#L172) | implemented | — | zone-persist tests | — |
| [FLS-T-013](flash-sim/technical.md#L184) | planned | 2026-11-14 | Planned acceptance FLS-A02: geometry/alignment/bit-transition limits per medium, absent versus permission-denied file, short/extra bytes, identity/layout mismatch and concurrent isolated runs; invalid image load leaves published state unchanged. Verified adapter milestone: test_file_media (17 cases), test_host_persist_startup; production namespaces and complete profile coverage pending (docs/implementing.md). | [GP-10](../plans/gpt_plan.md#L386) |
| [FLS-T-014](flash-sim/technical.md#L196) | planned | 2026-12-02 | Planned acceptance FLS-A03: fail every required publication barrier and each relevant record write/erase boundary, reopen using only durable bytes, assert no false durable success, no mixed generation and no replay of interrupted watering. Verified adapter milestone: test_file_media (both-adapter required-barrier matrix with reopened bytes). Queued-cancel continuity/failure coverage: test_ccu_runtime · test_operation_api · test_live_queue_http; full Werror218/218 and ASan/UBSan214/214 (RTOS excluded) pass. Complete integrated acknowledgement recovery and target-media qualification remain pending. | [GP-10](../plans/gpt_plan.md#L386) / [GP-11](../plans/gpt_plan.md#L400) |
| [FLS-T-015](flash-sim/technical.md#L216) | planned | — | Planned acceptance FLS-A04: isolated CI matrix covering every listed condition with reopened-media and output assertions, bounded wall/virtual deadlines and retained failing images; unsupported hardware durability shall remain an explicit qualification gap. | [GP-10](../plans/gpt_plan.md#L386) / [GP-36](../plans/gpt_plan.md#L750) |
| [FLT-F-001](fault-sim/functional.md#L5) | planned | — | Planned acceptance FLT-A01: schedule, apply, inspect and remove one supported fault per boundary family; submit unsupported target/mode and verify refusal, unchanged inputs and truthful timeline state. | [GP-24](../plans/gpt_plan.md#L580) |
| [FLT-F-002](fault-sim/functional.md#L17) | planned | — | Planned acceptance FLT-A02: inject common rail/bus failure plus stuck valve, remove only one input and verify remaining hazard/inhibition; remove all and verify separate product recovery/re-arm and no resumed dose. | [GP-24](../plans/gpt_plan.md#L580) |
| [FLT-T-001](fault-sim/technical.md#L5) | planned | — | [GS-44](LEGACY-REFERENCES.md#gs-44) | [GP-24](../plans/gpt_plan.md#L580) |
| [FLT-T-002](fault-sim/technical.md#L17) | implemented | — | S08 fault-injection tests · S07 tear matrix 0/4/8/12/16/18 | — |
| [FLT-T-003](fault-sim/technical.md#L29) | implemented | — | test_rs485_driver_faults | — |
| [FLT-T-004](fault-sim/technical.md#L41) | blocked | — | [GS-23](LEGACY-REFERENCES.md#gs-23)/[GS-24](LEGACY-REFERENCES.md#gs-24) | [GP-24](../plans/gpt_plan.md#L580)/[GP-21](../plans/gpt_plan.md#L540) |
| [FLT-T-005](fault-sim/technical.md#L53) | planned | — | Planned acceptance FLT-A03: concurrent runs with equal IDs, repeated seeded intermittent faults, overlapping overrides, reset with pending injection and isolated PC/VC reboot; compare canonical symptoms and prove no cross-run or unintended all-node reset. | [GP-24](../plans/gpt_plan.md#L580) |
| [FLT-T-006](fault-sim/technical.md#L65) | planned | — | Planned acceptance FLT-A04: bypass a detector intentionally and verify the behavioral oracle fails although injection state is effective; unsupported VC pressure fault shall not become hardware-qualified evidence. | [GP-24](../plans/gpt_plan.md#L580) |
| [PC-F-001](pc/functional.md#L5) | planned | — | [GS-29](LEGACY-REFERENCES.md#gs-29) | [GP-30](../plans/gpt_plan.md#L665) |
| [PC-F-002](pc/functional.md#L17) | implemented | — | SC16-SC22 | — |
| [PC-F-003](pc/functional.md#L29) | implemented | — | fault-ack SC69 | — |
| [PC-F-004](pc/functional.md#L47) | planned | — | Planned mode/authority matrix: blank/corrupt/valid program, WC-controlled reset, diagnostic host attached and mode switch while active; exactly one owner, no unintended actuation. | [GP-01](../plans/gpt_plan.md#L264)/[GP-33](../plans/gpt_plan.md#L706) |
| [PC-F-005](pc/functional.md#L59) | planned | — | Planned acceptance: each outlet, partial stop, meter loss and reserve changeover; no requested volume substituted for missing measurements. | [GP-20](../plans/gpt_plan.md#L526) |
| [PC-F-006](pc/functional.md#L71) | planned | — | Planned acceptance: alternating healthy pumps, one failed, both failed, low-flow caused by empty tank and resource boundary; no destructive retry on a shared hazard. | [GP-20](../plans/gpt_plan.md#L526) |
| [PC-F-007](pc/functional.md#L83) | planned | — | Planned acceptance: all four outlets sequenced, operator stop in each stage, incorrect setup symptom, missing telemetry and maximum timeout produce explicit terminal outcomes. | [GP-30](../plans/gpt_plan.md#L665) |
| [PC-F-008](pc/functional.md#L95) | planned | — | Planned read/write/readback tests in both modes; invalid limits rejected; active fault survives acknowledgement and selective service-counter reset. | [GP-20](../plans/gpt_plan.md#L526)/[GP-33](../plans/gpt_plan.md#L706) |
| [PC-F-009](pc/functional.md#L107) | planned | — | Planned waveform/state-table tests including 200/500 ms sharp, 100/1000 ms short, 100/100 ms frequent and one-second soft cycles; timing tolerance remains a target measurement parameter. | [GP-20](../plans/gpt_plan.md#L526)/[GP-34](../plans/gpt_plan.md#L722) |
| [PC-T-001](pc/technical.md#L5) | planned | — | [GS-09](LEGACY-REFERENCES.md#gs-09)/[GS-22](LEGACY-REFERENCES.md#gs-22) | [GP-20](../plans/gpt_plan.md#L526) |
| [PC-T-002](pc/technical.md#L17) | planned | — | [GS-25](LEGACY-REFERENCES.md#gs-25) | [GP-20](../plans/gpt_plan.md#L526) |
| [PC-T-003](pc/technical.md#L29) | planned | — | [GS-26](LEGACY-REFERENCES.md#gs-26) | [GP-20](../plans/gpt_plan.md#L526) |
| [PC-T-004](pc/technical.md#L41) | implemented | 2026-11-23 | test_pc · test_pc_node | — |
| [PC-T-005](pc/technical.md#L55) | implemented | 2026-12-01 | test_pc · test_pc_node · test_node_runtime (volatile acceptance/cache and real-wire scope; reboot authority remains gated) | — |
| [PC-T-006](pc/technical.md#L75) | implemented | — | test_pc | — |
| [PC-T-007](pc/technical.md#L87) | implemented | — | level round-trip tests | — |
| [PC-T-008](pc/technical.md#L99) | planned | — | [GS-01](LEGACY-REFERENCES.md#gs-01) | [GP-33](../plans/gpt_plan.md#L706) |
| [PC-T-009](pc/technical.md#L117) | planned | — | Planned concurrent-command tests for every request class, STOP/protection at each transition and invalid output maps; at most one admitted hydraulic operation. | [GP-18](../plans/gpt_plan.md#L497)/[GP-20](../plans/gpt_plan.md#L526)/[GP-33](../plans/gpt_plan.md#L706) |
| [PC-T-010](pc/technical.md#L129) | planned | — | Planned boundary tests at 5% and above, PWM saturation, sensor latency/staleness and blocked path; stability/overshoot acceptance requires approved bench-derived CP-04 bounds. | [GP-20](../plans/gpt_plan.md#L526) |
| [PC-T-011](pc/technical.md#L141) | planned | — | Planned pulse-train tests at zero, minimum, maximum, bounce and counter wrap; gravimetric dose error <= approved CP-03 envelope, including stop overshoot. | [GP-20](../plans/gpt_plan.md#L526)/[GP-34](../plans/gpt_plan.md#L722) |
| [PC-T-012](pc/technical.md#L153) | planned | — | Planned fault matrix: common reference error, wet sensor trip, frozen pressure, absent flow, empty tank and blocked valve; no simulator fault label enters controller diagnosis. | [GP-20](../plans/gpt_plan.md#L526)/[GP-21](../plans/gpt_plan.md#L540)/[GP-34](../plans/gpt_plan.md#L722) |
| [PC-T-013](pc/technical.md#L165) | planned | — | Planned capacity ledger for 128 KiB and power cuts at each record boundary; readback retains prior committed settings and conservative active-operation accounting. | [GP-09](../plans/gpt_plan.md#L372)/[GP-10](../plans/gpt_plan.md#L386)/[GP-33](../plans/gpt_plan.md#L706) |
| [PC-T-014](pc/technical.md#L177) | planned | — | Planned standalone tests: invalid RTC, backward/forward time jump, diagnostic attach, reset in delivery and missed occurrence; no duplicate or uncontrolled catch-up. | [GP-06](../plans/gpt_plan.md#L330)/[GP-33](../plans/gpt_plan.md#L706) |
| [PC-T-015](pc/technical.md#L189) | planned | — | Planned tests: dead-zone/full/empty level, missing echo, missing I2C device and stale conversion; units/validity round-trip without invented sensor values. | [GP-20](../plans/gpt_plan.md#L526)/[GP-34](../plans/gpt_plan.md#L722) |
| [SIM-F-001](sim/functional.md#L15) | implemented | — | test_simui_topology | — |
| [SIM-F-002](sim/functional.md#L48) | implemented | — | test_config · test_scenario | — |
| [SIM-F-003](sim/functional.md#L60) | implemented | — | test_simui_topology · test_sim_vc_add_to_wc_zones | — |
| [SIM-F-004](sim/functional.md#L83) | implemented | — | test_simui_topology | — |
| [SIM-F-005](sim/functional.md#L95) | implemented | — | test_simui_topology | — |
| [SIM-F-006](sim/functional.md#L107) | planned | 2026-11-14 | test_simui_topology (legacy component reference); UI-S05 and SIM-A01 (provenance qualification pending) | — |
| [SIM-F-007](sim/functional.md#L119) | planned | 2026-11-14 | test_simui_topology (legacy component reference); UI-S01 and SIM-A01 (provenance qualification pending) | — |
| [SIM-F-008](sim/functional.md#L131) | implemented | — | test_sim_speed | — |
| [SIM-F-009](sim/functional.md#L147) | implemented | — | test_simui_api | — |
| [SIM-F-010](sim/functional.md#L159) | planned | 2026-12-03 | test_physics · test_simui_topology (legacy component references); test_simui_wc_projection · test_sim_api (supported-host nested/flat VC pressure suppression and no VC pressure history; PC pressure retained); UI-S05/UI-S11 and SIM-A01 (full hardware-observability qualification pending) | — |
| [SIM-F-011](sim/functional.md#L171) | implemented | — | test_simui_topology | — |
| [SIM-F-012](sim/functional.md#L183) | planned | — | Planned acceptance SIM-A01: browser walkthrough of every window/field in test-ui.md using WC, PC, line and VC selection; attempt read-only edits and verify product commands traverse the product path. | — |
| [SIM-F-013](sim/functional.md#L195) | planned | — | Planned acceptance SIM-A02: replay a failing manual session headlessly at multiple pacing rates with identical ordered virtual observations; retaining media versus erasing it shall produce the documented distinct initial states. | — |
| [SIM-F-014](sim/functional.md#L207) | planned | — | Planned acceptance SIM-A03: clean isolated campaign with at least 50 distinct behavioral cases across the coverage allocation; introduce one false expectation and one unsupported capability and verify non-success exit/report without silently reducing the count. | [GP-36](../plans/gpt_plan.md#L750) |
| [SIM-F-015](sim/functional.md#L219) | planned | — | Planned acceptance SIM-A04: load all four fixtures, reject a 33rd product VC, show all 32 at maximum, distinguish the two defaults and run PC-only watering while proving no WC bus commands exist. | — |
| [SIM-T-001](sim/technical.md#L5) | planned | — | [GS-42](LEGACY-REFERENCES.md#gs-42) | [GP-19](../plans/gpt_plan.md#L512) / [GP-23](../plans/gpt_plan.md#L567) |
| [SIM-T-002](sim/technical.md#L17) | planned | — | [GS-42](LEGACY-REFERENCES.md#gs-42) | [GP-22](../plans/gpt_plan.md#L553) |
| [SIM-T-003](sim/technical.md#L29) | planned | — | [GS-43](LEGACY-REFERENCES.md#gs-43) | [GP-23](../plans/gpt_plan.md#L567) |
| [SIM-T-004](sim/technical.md#L41) | planned | — | [GS-45](LEGACY-REFERENCES.md#gs-45) | [GP-36](../plans/gpt_plan.md#L750) |
| [SIM-T-005](sim/technical.md#L53) | implemented | — | test_engine | — |
| [SIM-T-006](sim/technical.md#L65) | implemented | — | test_physics | — |
| [SIM-T-007](sim/technical.md#L77) | implemented | — | test_rs485_network | — |
| [SIM-T-008](sim/technical.md#L89) | implemented | — | test_simui_wc_projection · test_wc_sim_bridge | — |
| [SIM-T-009](sim/technical.md#L101) | implemented | — | test_file_media · test_sim_speed | — |
| [SIM-T-010](sim/technical.md#L113) | planned | 2026-12-03 | test_scenario (active-VC loss, PC loss and link/counter reset); SC074 (1,000,000 uL request active by 900 ms, VC loss at 1 s/reconnect at 14 s after local lease expiry, one START/OPEN and no restart). Planned full acceptance SIM-A05: trace browser/manual/scheduled/moisture commands through shared controller, wire, actuator and sensor paths; disconnect each adapter and verify natural failure instead of projection-created success. | [GP-19](../plans/gpt_plan.md#L512) / [GP-23](../plans/gpt_plan.md#L567) |
| [SIM-T-011](sim/technical.md#L132) | planned | — | Planned acceptance SIM-A06: same seed/input at x1/x2/x10 and with different polling clients yields identical canonical virtual trace; test same-instant stop/renewal, civil clock jump, reset with pending action and stale browser mutation. | [GP-23](../plans/gpt_plan.md#L567) |
| [SIM-T-012](sim/technical.md#L144) | planned | 2026-12-03 | test_simui_wc_projection · test_sim_api (bounded supported-host pressure separation); planned acceptance SIM-A07: full adapter inventory review, conservation residual over repeat cycles, sensor lag/invalidity and simultaneous replies; report the hardware evidence still required for every unqualified limit. | [GP-22](../plans/gpt_plan.md#L553) |
| [SIM-T-013](sim/technical.md#L161) | planned | — | Planned acceptance SIM-A08: clean host-only build/campaign, two concurrent isolated runs, deliberate assertion failure, hang, stale-media contamination and missing-browser dependency; verify bounded non-success plus replay artifacts, with no claim that host pass proves target operation. | [GP-36](../plans/gpt_plan.md#L750) |
| [SYS-F-001](system/functional.md#L5) | planned | — | [GS-07](LEGACY-REFERENCES.md#gs-07) | [GP-18](../plans/gpt_plan.md#L497) |
| [SYS-F-002](system/functional.md#L17) | planned | — | [GS-16](LEGACY-REFERENCES.md#gs-16) | [GP-06](../plans/gpt_plan.md#L330)/[GP-34](../plans/gpt_plan.md#L722) |
| [SYS-F-003](system/functional.md#L29) | planned | — | [GS-30](LEGACY-REFERENCES.md#gs-30) | [GP-30](../plans/gpt_plan.md#L665) |
| [SYS-F-004](system/functional.md#L41) | planned | — | [GS-31](LEGACY-REFERENCES.md#gs-31) | [GP-31](../plans/gpt_plan.md#L678) |
| [SYS-F-005](system/functional.md#L53) | planned | — | [GS-41](LEGACY-REFERENCES.md#gs-41) | [GP-39](../plans/gpt_plan.md#L791) |
| [SYS-F-006](system/functional.md#L65) | planned | — | system/acceptance.md SA-01, SA-02, SA-03 (specified, not executed) | requirements-to-architecture |
| [SYS-F-007](system/functional.md#L77) | planned | — | system/acceptance.md SA-03, SA-04 (specified, not executed) | requirements-to-architecture |
| [SYS-F-008](system/functional.md#L89) | planned | — | system/acceptance.md SA-05, SA-06 (specified, not executed) | requirements-to-architecture |
| [SYS-F-009](system/functional.md#L101) | planned | — | system/acceptance.md SA-07 (specified, not executed) | requirements-to-architecture |
| [SYS-F-010](system/functional.md#L113) | planned | — | system/acceptance.md SA-12 (specified, not executed) | requirements-to-architecture |
| [SYS-F-011](system/functional.md#L125) | planned | — | system/acceptance.md SA-08, SA-09 (specified, not executed) | requirements-to-architecture |
| [SYS-T-001](system/technical.md#L5) | blocked | — | [GS-01](LEGACY-REFERENCES.md#gs-01)/[GS-02](LEGACY-REFERENCES.md#gs-02) | [GP-04](../plans/gpt_plan.md#L303) |
| [SYS-T-002](system/technical.md#L17) | planned | 2026-12-02 | [GS-07](LEGACY-REFERENCES.md#gs-07)/[GS-12](LEGACY-REFERENCES.md#gs-12) (full draw-class/target qualification pending); test_ccu_runtime · test_wc_coordinator · test_operation_api · test_control_run_api · test_host_owner_http · test_browser_watering; live FIFO/cancel coverage: test_host_control_owner · test_live_queue_http · webui/tests/queue.node.cjs; full Werror218/218, ASan/UBSan214/214 (RTOS excluded), Node320/320 and clean Arm ELF4/4 pass | [GP-18](../plans/gpt_plan.md#L497) |
| [SYS-T-003](system/technical.md#L49) | planned | 2026-11-14 | [GS-05](LEGACY-REFERENCES.md#gs-05)/[GS-06](LEGACY-REFERENCES.md#gs-06); test_operation_store · test_ccu_runtime · test_operation_api · test_host_owner_http (verified retained-key/owner and two-zone retry milestones; full remaining contracts pending; docs/implementing.md) | [GP-18](../plans/gpt_plan.md#L497) |
| [SYS-T-004](system/technical.md#L61) | planned | — | [GS-13](LEGACY-REFERENCES.md#gs-13)/[GS-16](LEGACY-REFERENCES.md#gs-16) | [GP-06](../plans/gpt_plan.md#L330) |
| [SYS-T-005](system/technical.md#L73) | planned | 2026-12-01 | [GS-19](LEGACY-REFERENCES.md#gs-19); test_operation_store · test_ccu_runtime · test_watering_loop · test_operation_compact · test_idle_recovery_http · test_host_owner_http (software occurrence/idle-recovery milestone and durable reservation/settlement, rebase and restriction preservation; unknown-water reconciliation, target durability/RTC qualification pending; docs/implementing.md) | [GP-11](../plans/gpt_plan.md#L400) |
| [SYS-T-006](system/technical.md#L87) | planned | 2026-11-15 | [GS-23](LEGACY-REFERENCES.md#gs-23)/[GS-24](LEGACY-REFERENCES.md#gs-24); test_wc_coordinator · test_ccu_runtime · test_host_owner_http (verified electrical-only ACK classification, qualified fresh quiet-flow observation and preserved uncertainty; full fault scope and installed hydraulic qualification pending; docs/implementing.md) | [GP-18](../plans/gpt_plan.md#L497)/[GP-21](../plans/gpt_plan.md#L540) |
| [SYS-T-007](system/technical.md#L99) | planned | — | [GS-14](LEGACY-REFERENCES.md#gs-14)/[GS-25](LEGACY-REFERENCES.md#gs-25) | [GP-21](../plans/gpt_plan.md#L540) |
| [SYS-T-008](system/technical.md#L111) | planned | 2026-12-01 | [GS-18](LEGACY-REFERENCES.md#gs-18)/[GS-32](LEGACY-REFERENCES.md#gs-32); test_config_service · test_configuration_api · test_host_control_owner · test_ccu_runtime · test_browser_watering · test_host_owner_http (pure inspection/effective explanation and portable validation milestones; full provenance/calibration/target closure pending; docs/implementing.md) | [GP-09](../plans/gpt_plan.md#L372) |
| [SYS-T-009](system/technical.md#L131) | planned | 2026-11-14 | [GS-19](LEGACY-REFERENCES.md#gs-19)/[GS-33](LEGACY-REFERENCES.md#gs-33); test_file_media · test_wc_config_faults · test_host_persist_startup (verified adapter/refusal milestones only; product per-response durable composition pending; docs/implementing.md) | [GP-10](../plans/gpt_plan.md#L386) |
| [SYS-T-010](system/technical.md#L143) | planned | 2026-12-03 | [GS-05](LEGACY-REFERENCES.md#gs-05)/[GS-34](LEGACY-REFERENCES.md#gs-34) (complete typed history/physical attribution pending); test_operation_api · test_ccu_runtime · test_browser_history · test_browser_diagnostics · test_host_owner_http (typed retained-ID readback and shared strict Diagnostics evidence; docs/implementing.md) | [GP-27](../plans/gpt_plan.md#L623) |
| [SYS-T-011](system/technical.md#L172) | planned | — | [GS-35](LEGACY-REFERENCES.md#gs-35)/[GS-36](LEGACY-REFERENCES.md#gs-36) | [GP-27](../plans/gpt_plan.md#L623) |
| [SYS-T-012](system/technical.md#L184) | planned | — | [GS-37](LEGACY-REFERENCES.md#gs-37) | [GP-32](../plans/gpt_plan.md#L692) |
| [SYS-T-013](system/technical.md#L196) | planned | — | [GS-17](LEGACY-REFERENCES.md#gs-17) | [GP-34](../plans/gpt_plan.md#L722) |
| [SYS-T-014](system/technical.md#L208) | planned | — | [GS-46](LEGACY-REFERENCES.md#gs-46) | [GP-37](../plans/gpt_plan.md#L764) |
| [SYS-T-015](system/technical.md#L220) | implemented | — | test_units | — |
| [SYS-T-016](system/technical.md#L232) | implemented | 2026-11-23 | test_time · test_rs485_runtime | — |
| [SYS-T-017](system/technical.md#L246) | planned | 2026-11-14 | s02-size-report.md · s19-resource-ledger.md (component evidence); system/acceptance.md SA-11 (complete-service qualification pending) | — |
| [SYS-T-018](system/technical.md#L258) | planned | — | system/acceptance.md SA-10 (specified, not executed) | requirements-to-architecture |
| [SYS-T-019](system/technical.md#L270) | planned | — | system/acceptance.md SA-05, SA-11 (specified, not executed) | requirements-to-architecture |
| [SYS-T-020](system/technical.md#L282) | planned | — | system/acceptance.md SA-06, SA-10, SA-11 (specified, not executed) | requirements-to-architecture |
| [SYS-T-021](system/technical.md#L294) | planned | — | system/acceptance.md SA-13 (specified, not executed) | requirements-to-architecture |
| [UI-F-001](webui/functional.md#L36) | planned | — | [GS-38](LEGACY-REFERENCES.md#gs-38) | [GP-29](../plans/gpt_plan.md#L650) |
| [UI-F-002](webui/functional.md#L48) | planned | — | [GS-39](LEGACY-REFERENCES.md#gs-39) | [GP-29](../plans/gpt_plan.md#L650) |
| [UI-F-003](webui/functional.md#L60) | planned | — | [GS-38](LEGACY-REFERENCES.md#gs-38) | [GP-39](../plans/gpt_plan.md#L791) |
| [UI-F-004](webui/functional.md#L72) | implemented | — | test_wc_api | — |
| [UI-F-005](webui/functional.md#L101) | planned | 2026-11-14 | test_wc_api (component reference) · UI-AC-01 · UI-AC-10 (planned) | — |
| [UI-F-006](webui/functional.md#L145) | planned | 2026-12-05 | test_wc_api (legacy component reference); owner-mode and bounded control acceptance planned | — |
| [UI-F-007](webui/functional.md#L175) | planned | 2026-12-05 | test_wc_api · test_configuration_api · test_host_control_owner · test_browser_watering · test_host_owner_http (pure draft/effective inspection milestone; native-browser acceptance remains gated) | — |
| [UI-F-008](webui/functional.md#L219) | planned | 2026-12-03 | test_browser_diagnostics (scoped owner inspection and explicit retained-ID lookup, typed absence/unknown, authority/generation/hidden/deadline guards and shared History rendering) · test_control_run_api · test_ccu_runtime (existing pure readiness contract); complete UI-AC-10 · UI-AC-12 native-browser/physical qualification planned | — |
| [UI-F-009](webui/functional.md#L267) | planned | 2026-11-14 | test_wc_api (component reference) · UI-AC-05 · UI-AC-15 (planned) | — |
| [UI-F-010](webui/functional.md#L298) | planned | 2026-12-05 | test_wc_api (legacy component reference); owner maintenance acceptance planned | — |
| [UI-F-011](webui/functional.md#L324) | planned | 2026-12-05 | test_wc_api · test_operation_api · test_ccu_runtime · test_browser_history (atomic recent export, typed retained-ID lookup, range/source/quality/coverage and stale-response guards); native-browser downloads/layout remain qualification gates | — |
| [UI-F-012](webui/functional.md#L373) | planned | 2026-12-05 | test_wc_api (legacy component reference); owner checks and reviewed hydraulic authorization planned | — |
| [UI-F-013](webui/functional.md#L400) | planned | 2026-11-14 | test_wc_api (component reference) · UI-AC-14 (planned) | — |
| [UI-F-014](webui/functional.md#L445) | planned | — | UI-AC-01 · UI-AC-02 · UI-AC-03 (planned, screen-specification.md) | [GP-29](../plans/gpt_plan.md#L650) |
| [UI-F-015](webui/functional.md#L463) | planned | — | UI-AC-04 · UI-AC-05 (planned) | [GP-07](../plans/gpt_plan.md#L344)/[GP-09](../plans/gpt_plan.md#L372) |
| [UI-F-016](webui/functional.md#L482) | planned | — | UI-AC-06 · UI-AC-07 (planned) | [GP-07](../plans/gpt_plan.md#L344)/[GP-08](../plans/gpt_plan.md#L358)/[GP-29](../plans/gpt_plan.md#L650) |
| [UI-F-017](webui/functional.md#L500) | planned | — | UI-AC-07 (planned) | [GP-08](../plans/gpt_plan.md#L358)/[GP-29](../plans/gpt_plan.md#L650) |
| [UI-F-018](webui/functional.md#L516) | planned | 2026-12-02 | UI-AC-08 · UI-AC-09 (native-browser/physical qualification planned); webui/tests/queue.node.cjs (30/30, including long-gap freshness recovery and stable-intent confirmation regressions) · test_operation_api · test_ccu_runtime · test_live_queue_http; full Werror218/218, ASan/UBSan214/214 (RTOS excluded), Node320/320 and clean Arm ELF4/4 pass | [GP-18](../plans/gpt_plan.md#L497)/[GP-29](../plans/gpt_plan.md#L650) |
| [UI-F-019](webui/functional.md#L557) | planned | — | UI-AC-09 · UI-AC-10 (planned) | [GP-21](../plans/gpt_plan.md#L540)/[GP-26](../plans/gpt_plan.md#L610)/[GP-29](../plans/gpt_plan.md#L650) |
| [UI-F-020](webui/functional.md#L575) | planned | — | UI-AC-11 (planned) | [GP-12](../plans/gpt_plan.md#L415)/[GP-30](../plans/gpt_plan.md#L665)/[GP-31](../plans/gpt_plan.md#L678) |
| [UI-F-021](webui/functional.md#L592) | planned | 2026-12-03 | UI-AC-12 (full acceptance planned); test_browser_history (strict recorded fields in recent/retained/export, shared retained-evidence helpers, non-escalating isolation labels); test_browser_diagnostics (explicit retained-ID evidence and exact shared classification/rendering) | [GP-27](../plans/gpt_plan.md#L623)/[GP-28](../plans/gpt_plan.md#L637)/[GP-29](../plans/gpt_plan.md#L650) |
| [UI-F-022](webui/functional.md#L625) | planned | — | UI-AC-13 · UI-AC-14 (planned) | [GP-30](../plans/gpt_plan.md#L665)/[GP-32](../plans/gpt_plan.md#L692) |
| [UI-F-023](webui/functional.md#L642) | planned | — | UI-AC-15 · UI-AC-16 (planned) | [GP-09](../plans/gpt_plan.md#L372)/[GP-39](../plans/gpt_plan.md#L791) |
| [UI-F-024](webui/functional.md#L660) | planned | — | UI-AC-17 · UI-AC-18 (planned) | — |
| [UI-F-025](webui/functional.md#L679) | planned | — | UI-AC-02 · UI-AC-03 · UI-AC-18 (planned) | [GP-29](../plans/gpt_plan.md#L650)/[GP-35](../plans/gpt_plan.md#L737) |
| [UI-F-026](webui/functional.md#L696) | planned | — | UI-AC-19 · UI-AC-21 · UI-AC-22 · UI-AC-24 (planned) | [GP-29](../plans/gpt_plan.md#L650)/[GP-35](../plans/gpt_plan.md#L737) |
| [UI-F-027](webui/functional.md#L722) | planned | — | UI-AC-20 (planned) | [GP-09](../plans/gpt_plan.md#L372)/[GP-25](../plans/gpt_plan.md#L593)/[GP-29](../plans/gpt_plan.md#L650) |
| [UI-T-001](webui/technical.md#L13) | planned | 2026-12-03 | [GS-34](LEGACY-REFERENCES.md#gs-34)/[GS-35](LEGACY-REFERENCES.md#gs-35) (complete history qualification planned); test_wc_api (qualified scalar export and six history-pages strict-query/set/pin/hole/wrap/pre-output cases); test_browser_history (bounded owner export) | [GP-28](../plans/gpt_plan.md#L637) |
| [UI-T-002](webui/technical.md#L44) | planned | — | [GS-40](LEGACY-REFERENCES.md#gs-40) | [GP-26](../plans/gpt_plan.md#L610) |
| [UI-T-003](webui/technical.md#L56) | implemented | — | test_webui_serve | — |
| [UI-T-004](webui/technical.md#L68) | implemented | — | test_cors · test_http | — |
| [UI-T-005](webui/technical.md#L80) | planned | — | [GS-38](LEGACY-REFERENCES.md#gs-38) · UI-AC-19 · UI-AC-20 · UI-AC-21 · UI-AC-22 · UI-AC-23 · UI-AC-24 (planned) | [GP-35](../plans/gpt_plan.md#L737) |
| [UI-T-006](webui/technical.md#L95) | planned | — | UI-AC-09 · UI-AC-10 · UI-AC-14 (planned) | [GP-25](../plans/gpt_plan.md#L593)/[GP-26](../plans/gpt_plan.md#L610)/[GP-29](../plans/gpt_plan.md#L650) |
| [UI-T-007](webui/technical.md#L113) | planned | — | UI-AC-05 · UI-AC-08 · UI-AC-15 (planned) | [GP-09](../plans/gpt_plan.md#L372)/[GP-25](../plans/gpt_plan.md#L593)/[GP-29](../plans/gpt_plan.md#L650) |
| [UI-T-008](webui/technical.md#L136) | planned | 2026-12-01 | UI-AC-10 · UI-AC-12 (complete native-browser acceptance planned); test_browser_live_status · test_browser_service_controls · test_http (owner projection/freshness, delayed/invalidated readback, explicit recovery, sticky transport failures; docs/implementing.md) | [GP-26](../plans/gpt_plan.md#L610)/[GP-28](../plans/gpt_plan.md#L637)/[GP-29](../plans/gpt_plan.md#L650) |
| [UI-T-009](webui/technical.md#L162) | planned | — | UI-AC-12 · UI-AC-14 · UI-AC-16 (planned) | [GP-28](../plans/gpt_plan.md#L637)/[GP-32](../plans/gpt_plan.md#L692)/[GP-39](../plans/gpt_plan.md#L791) |
| [UI-T-010](webui/technical.md#L180) | planned | — | UI-AC-17 · UI-AC-18 (planned) | — |
| [UI-T-011](webui/technical.md#L198) | planned | — | UI-AC-20 (planned) | [GP-09](../plans/gpt_plan.md#L372)/[GP-25](../plans/gpt_plan.md#L593)/[GP-29](../plans/gpt_plan.md#L650) |
| [UI-T-012](webui/technical.md#L227) | planned | — | UI-AC-21 · UI-AC-23 (planned) | [GP-26](../plans/gpt_plan.md#L610)/[GP-28](../plans/gpt_plan.md#L637)/[GP-29](../plans/gpt_plan.md#L650) |
| [UI-T-013](webui/technical.md#L255) | planned | — | UI-AC-23 (planned) | [GP-28](../plans/gpt_plan.md#L637)/[GP-29](../plans/gpt_plan.md#L650)/[GP-35](../plans/gpt_plan.md#L737) |
| [UI-T-014](webui/technical.md#L281) | planned | — | UI-AC-22 · UI-AC-23 (planned) | [GP-27](../plans/gpt_plan.md#L623)/[GP-28](../plans/gpt_plan.md#L637)/[GP-29](../plans/gpt_plan.md#L650) |
| [VC-F-001](vc/functional.md#L5) | deprecated | 2026-11-14 | test_vc | — |
| [VC-F-002](vc/functional.md#L27) | planned | — | Planned one-plant/group fixtures; opening one VC cannot address a subgroup; commanded/electrical/unsupported-position states remain separate in status. | [GP-14](../plans/gpt_plan.md#L443)/[GP-34](../plans/gpt_plan.md#L722) |
| [VC-F-003](vc/functional.md#L39) | planned | — | Planned telemetry tests: unplug temperature, short/open soil input where detectable, stale ADC and uncalibrated light; report channel-specific unavailable/invalid states. | [GP-14](../plans/gpt_plan.md#L443)/[GP-34](../plans/gpt_plan.md#L722) |
| [VC-F-004](vc/functional.md#L51) | planned | — | Planned detectability matrix: disconnected coil, shorted coil, stuck-open/stuck-closed mechanism, failed divider and absent supply; indistinguishable observations must not yield different certain diagnoses. | [GP-21](../plans/gpt_plan.md#L540)/[GP-34](../plans/gpt_plan.md#L722) |
| [VC-F-005](vc/functional.md#L63) | planned | — | Planned waveform tests: 200 ms flash every two seconds for link loss, two-second startup ramp, one-second on/off fault; frequent pattern and soft curve need approved timing/tolerance. | [GP-34](../plans/gpt_plan.md#L722) |
| [VC-T-001](vc/technical.md#L5) | implemented | 2026-12-03 | test_vc; test_scenario (active-VC-loss lease-expiry/no-restart regression); SC074 (headless de-energization/no-restart, not wire/physical qualification) | — |
| [VC-T-002](vc/technical.md#L22) | implemented | — | test_vc | — |
| [VC-T-003](vc/technical.md#L34) | implemented | — | test_node_identity | — |
| [VC-T-004](vc/technical.md#L46) | planned | — | [GS-08](LEGACY-REFERENCES.md#gs-08) | [GP-14](../plans/gpt_plan.md#L443) |
| [VC-T-005](vc/technical.md#L64) | planned | — | Planned ADC fixtures plus bench mapping of each detectable electrical fault; physically jammed valve with normal voltage must not produce a fabricated position result. | [GP-21](../plans/gpt_plan.md#L540)/[GP-34](../plans/gpt_plan.md#L722) |
| [VC-T-006](vc/technical.md#L76) | planned | — | Planned tests: sample before warm-up, parasite voltage, short/open input, bad DS18B20 integrity, conversion timeout and light saturation; invalid channels never become moisture-policy evidence. | [GP-34](../plans/gpt_plan.md#L722) |
| [VC-T-007](vc/technical.md#L88) | planned | — | Planned exact-boundary timer tests, delayed duplicate OPEN, UART blocked, reset while energized and power brownout; output off within approved target CP-11 bound. | [GP-14](../plans/gpt_plan.md#L443)/[GP-34](../plans/gpt_plan.md#L722) |
| [VC-T-008](vc/technical.md#L100) | planned | — | Planned blank, torn, duplicate-serial/address and interrupted-provisioning tests; no wrong node energizes; exact erase geometry/endurance ledger required before deployment. | [GP-14](../plans/gpt_plan.md#L443)/[GP-17](../plans/gpt_plan.md#L484)/[GP-34](../plans/gpt_plan.md#L722) |
| [VC-T-009](vc/technical.md#L112) | planned | — | Planned cadence/counter tests, reset during open interval and invalid-sensor precheck; report unsupported pre-energization coil discrimination rather than pass. | [GP-21](../plans/gpt_plan.md#L540)/[GP-34](../plans/gpt_plan.md#L722) |
| [WC-F-001](wc/functional.md#L5) | planned | 2026-11-14 | [GS-09](LEGACY-REFERENCES.md#gs-09); test_config_service · test_ccu_runtime (verified four/eight-plant basis, 35-zone profile and advancing-time dispatch; production/physical qualification pending; docs/implementing.md) | [GP-07](../plans/gpt_plan.md#L344)/[GP-09](../plans/gpt_plan.md#L372) |
| [WC-F-002](wc/functional.md#L17) | planned | 2026-11-14 | [GS-10](LEGACY-REFERENCES.md#gs-10)/[GS-11](LEGACY-REFERENCES.md#gs-11); test_ccu_runtime · test_watering_loop (verified typed policy/soil binding, retained state and OFF-enable milestones; production routing and durable policy recovery pending; docs/implementing.md) | [GP-08](../plans/gpt_plan.md#L358) |
| [WC-F-003](wc/functional.md#L29) | planned | — | [GS-15](LEGACY-REFERENCES.md#gs-15) | [GP-07](../plans/gpt_plan.md#L344) |
| [WC-F-004](wc/functional.md#L41) | planned | — | [GS-20](LEGACY-REFERENCES.md#gs-20) | [GP-39](../plans/gpt_plan.md#L791) |
| [WC-F-005](wc/functional.md#L53) | planned | — | [GS-20](LEGACY-REFERENCES.md#gs-20) | [GP-40](../plans/gpt_plan.md#L804) |
| [WC-F-006](wc/functional.md#L65) | planned | — | [GS-29](LEGACY-REFERENCES.md#gs-29)/[GS-30](LEGACY-REFERENCES.md#gs-30) | [GP-30](../plans/gpt_plan.md#L665) |
| [WC-F-007](wc/functional.md#L83) | planned | — | Planned acceptance: default and 32-VC fixtures; missing PC, duplicate identity, unknown time and disconnected WiFi produce distinct readiness reasons; confirmation cannot override missing hydraulic prerequisites. | [GP-19](../plans/gpt_plan.md#L512)/[GP-21](../plans/gpt_plan.md#L540) |
| [WC-F-008](wc/functional.md#L95) | planned | — | Planned acceptance: close all browsers and disconnect WiFi through a scheduled occurrence; eligible work executes once, invalid-time work does not start, STOP remains effective. | [GP-19](../plans/gpt_plan.md#L512)/[GP-34](../plans/gpt_plan.md#L722) |
| [WC-F-009](wc/functional.md#L107) | planned | — | Planned acceptance: run each depth with an unreachable VC, failed PSU sample and unsupported valve-position check; retain per-check outcomes and never synthesize PASS. | [GP-21](../plans/gpt_plan.md#L540)/[GP-30](../plans/gpt_plan.md#L665) |
| [WC-F-010](wc/functional.md#L119) | planned | — | Planned acceptance: replace a VC at the same address with a new serial; no old calibration or lifetime counter silently becomes the new device's verified data; reject inverted thresholds and incompatible revisions. | [GP-09](../plans/gpt_plan.md#L372)/[GP-21](../plans/gpt_plan.md#L540) |
| [WC-F-011](wc/functional.md#L131) | planned | — | Planned acceptance: mains loss, stale PSU UART, missing temperature and storage failure each produce honest states; emergency stop precedes any storage wait. | [GP-31](../plans/gpt_plan.md#L678) |
| [WC-F-012](wc/functional.md#L143) | planned | — | Planned acceptance: populate every approved series for the retention interval at maximum inventory; verify wrap/gaps and typed watering/event queries. A scalar-slot count alone is not acceptance. | [GP-11](../plans/gpt_plan.md#L400)/[GP-24](../plans/gpt_plan.md#L580) |
| [WC-T-001](wc/technical.md#L5) | planned | — | [GS-10](LEGACY-REFERENCES.md#gs-10)/[GS-14](LEGACY-REFERENCES.md#gs-14) | [GP-08](../plans/gpt_plan.md#L358) |
| [WC-T-002](wc/technical.md#L17) | planned | — | [GS-13](LEGACY-REFERENCES.md#gs-13) | [GP-08](../plans/gpt_plan.md#L358) |
| [WC-T-003](wc/technical.md#L29) | planned | 2026-11-15 | [GS-12](LEGACY-REFERENCES.md#gs-12)/[GS-21](LEGACY-REFERENCES.md#gs-21); test_budget · test_operation_store · test_ccu_runtime · test_host_owner_http (verified V5 shared normal-irrigation reservation/settlement, caps and intervals; wet maintenance/test integration and full qualification pending; docs/implementing.md) | [GP-12](../plans/gpt_plan.md#L415) |
| [WC-T-004](wc/technical.md#L41) | planned | 2026-11-15 | [GS-21](LEGACY-REFERENCES.md#gs-21); test_budget · test_operation_store · test_host_control_owner · test_host_owner_http (verified explicit initial inventory, protected reserve, unknown fence and no-refill reopen; level/geometry qualification and measured refill/reconciliation pending; docs/implementing.md) | [GP-12](../plans/gpt_plan.md#L415) |
| [WC-T-005](wc/technical.md#L53) | planned | — | [GS-27](LEGACY-REFERENCES.md#gs-27) | [GP-31](../plans/gpt_plan.md#L678) |
| [WC-T-006](wc/technical.md#L65) | planned | — | [GS-28](LEGACY-REFERENCES.md#gs-28) | [GP-31](../plans/gpt_plan.md#L678) |
| [WC-T-007](wc/technical.md#L77) | implemented | 2026-12-03 | test_wc_coordinator; test_scenario (active-VC/PC-link loss and reinitialization); SC074 (active dose, one START/OPEN, no reconnect restart; headless only) | — |
| [WC-T-008](wc/technical.md#L96) | implemented | — | test_dose_cycle · SC01-SC96 | — |
| [WC-T-009](wc/technical.md#L108) | implemented | — | boot-readiness/cancel tests | — |
| [WC-T-010](wc/technical.md#L120) | planned | — | — | [GP-19](../plans/gpt_plan.md#L512) |
| [WC-T-011](wc/technical.md#L132) | implemented | — | test_wc_api | — |
| [WC-T-012](wc/technical.md#L144) | implemented | — | test_wc_persist | — |
| [WC-T-013](wc/technical.md#L156) | planned | — | [GS-14](LEGACY-REFERENCES.md#gs-14) | [GP-21](../plans/gpt_plan.md#L540) |
| [WC-T-014](wc/technical.md#L168) | planned | — | [GS-39](LEGACY-REFERENCES.md#gs-39) | [GP-25](../plans/gpt_plan.md#L593) |
| [WC-T-015](wc/technical.md#L180) | planned | — | [GS-31](LEGACY-REFERENCES.md#gs-31) | [GP-31](../plans/gpt_plan.md#L678) |
| [WC-T-016](wc/technical.md#L192) | implemented | — | test_provisioning | — |
| [WC-T-017](wc/technical.md#L210) | planned | — | Planned component contract tests: independent resets/link cuts, stale replies and protection-versus-enable conflict; no cross-link state confusion. | [GP-31](../plans/gpt_plan.md#L678)/[GP-34](../plans/gpt_plan.md#L722) |
| [WC-T-018](wc/technical.md#L222) | planned | — | Planned pin/peripheral ledger review plus target compile; gate display orientation, PSU timer conflicts and unmapped CCU supply control until schematic evidence exists. | [GP-01](../plans/gpt_plan.md#L264)/[GP-34](../plans/gpt_plan.md#L722) |
| [WC-T-019](wc/technical.md#L234) | planned | — | Planned boundary tests at warning/trip/recovery limits, stale ADC and 1-Wire CRC/missing-device faults; measured target reaction <= approved CP-11/CP-12 bounds. | [GP-31](../plans/gpt_plan.md#L678)/[GP-34](../plans/gpt_plan.md#L722) |
| [WC-T-020](wc/technical.md#L246) | planned | — | Planned acceptance: overload one rail while the other remains within limits; failed enable and repeated heartbeat loss cannot create unbounded restart cycles. Exact delays/retries require CP-12 approval. | [GP-31](../plans/gpt_plan.md#L678) |
| [WC-T-021](wc/technical.md#L258) | planned | — | Planned stress tests: SD busy, NOR write, display refresh and maximum telemetry concurrently; bounded queue rejection and STOP service within approved timing budget. | [GP-19](../plans/gpt_plan.md#L512)/[GP-34](../plans/gpt_plan.md#L722) |
| [WC-T-022](wc/technical.md#L270) | planned | — | Planned exact-size ledger and full-profile retention test; interrupt each publication/compaction boundary and recover the previous valid essential generation. | [GP-09](../plans/gpt_plan.md#L372)/[GP-10](../plans/gpt_plan.md#L386)/[GP-11](../plans/gpt_plan.md#L400) |
