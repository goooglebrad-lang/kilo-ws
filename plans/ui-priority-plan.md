# UI Gap And Implementation Plan

Updated: 2026-12-05. Execution priority: all outstanding product web, fixed
local-display and simulator-workbench UI features are the highest-priority work.
Required backend, safety, commissioning and qualification dependencies precede the
features they enable. This is a plan, not approval of unresolved policies or a
claim that planned requirements are implemented.

## Evidence And Limits

On 2026-12-05, the requested server on port 8080 was stopped. An isolated,
ephemeral simulator with `configs/simui_topology.json`, no control profile and
no persistent media was run on ports 18080/18081, then stopped. Chromium captured
full-page screenshots of all nine product sections at the browser's desktop
viewport. Files: `/tmp/kilo/ui-audit-{dashboard,control,watering,diagnostics,configuration,maintenance,history,system-checks,updates}.png`.
These temporary files are not durable project evidence. The comparison uses those
screens, current source, [screen specification](../requirements/webui/screen-specification.md)
and [UI requirements](../requirements/webui/functional.md). Data are simulator
observations, not physical measurements. No mutations, mobile, accessibility,
commissioned-owner or target hardware scenarios were exercised. An unavailable
owner, empty history, or disabled feature in this fixture is not itself proof of a
missing implementation; source and full acceptance criteria determine gaps.

## Gap Inventory

| Area and requirements | Observed state / remaining gap | Dependencies and acceptance |
| --- | --- | --- |
| Shell and Dashboard, W00/W05; UI-F-001/002/003/004/005/014/025, UI-T-002/003/004/005/006/008 | Nine sections and basic status render; no zone-centric overview or visible simulator provenance in captured dashboard. Durable notifications, localization selection, source-quality, stale/invalid/unsupported states and accessible responsive interaction need completion or qualification. | Capabilities and authoritative observations; verify W00/W05, UI-AC-01..04/10 across devices; do not invent reserve or VC pressure. |
| Setup, inventory and topology, W01-W04; UI-F-009/015 | Configuration shows WiFi, discovered network and unavailable owner zones; setup checklist, full time provisioning and real-device mapping/replacement/reassignment workflows are not complete. | Commissioned identity, capability, revision/CAS, disarm and active-work safeguards. UI-AC-04/05; never create virtual devices in product UI. |
| Policy and scheduling, W06-W08; UI-F-007/016/017 | Watering provides structured owner policy, draft inspection and saved preview, but required zone cards, complete schedule interaction, calibration/campaign explanation and contextual review remain incomplete. | Service projection, calibration and source-specific limits; UI-AC-06/07/15; no unapproved fallback. |
| Manual, queue and recovery, W09-W11; UI-F-006/018 | Existing controls, manual owner path, queue and STOP/ABORT are partial. Complete lifecycle, command identity and uncertainty, actionable inhibits, dirty-form-safe protective controls and deliberate audited re-enable. | Authoritative owner, persistent identity and qualified isolation; UI-AC-08..10. Acknowledgement is not physical closure. |
| Faults and diagnostics, W12/W13/W17; UI-F-008/019/021 | Captured diagnostics offers inventory, sensors and retained-ID lookup but not the complete fault inbox, device drill-down and scoped evidence/acknowledgement/recovery contract. | Fault service, trustworthy identity, source freshness and recovery policy; UI-AC-09/10. |
| Maintenance and power, W14/W15; UI-F-010/020 | The captured owner-mode page explicitly says fill/prime/blowout/load are unsupported and ledger unavailable. Complete bounded workflows, conservative tank accounting, progress and safe shutdown only when services support them. | Exclusive owner, qualified ledger, physical isolation and PSU/shutdown contracts; UI-AC-11. Unsupported actions stay disabled and explained. |
| History and telemetry, W16/W18; UI-F-011/021, UI-T-001/009 | Basic history, scalar usage and chart controls exist; complete typed owner evidence, accessible table/chart, source coverage, pinned multi-page/export and merged/archive semantics remain incomplete. | Bounded typed history, storage, clock/quality and export contracts; UI-AC-12; no inferred complete consumption. |
| Checks and updates, W19/W20; UI-F-012/013/022 | Captured pages expose simple check and upload/activate controls. Full scope, evidence, cancellation, target selection, actual observed version and recovery workflows require completion. | Check owner and explicit hydraulic authorization; update target/capability, image verification and recovery contracts. UI-AC-13/14; no invented authenticity or rollback. |
| Settings, backup and reset, W21-W23; UI-F-023/014 | Configuration lacks full capability-backed diagnostic settings and backup/import/reset review; shared confirmation, conflict, help and failure patterns need complete coverage. | Revision-safe service APIs, validated import, disarm, secret protection and scope-specific reset; UI-AC-15/16. |
| Fixed local UI, L00-L08; UI-F-024, UI-T-010 | Not observable in browser snapshots. Required seven-key/display workflows and target qualification remain planned. | Existing display/keys only, panel/stop-mapping decisions, driver, memory and hardware qualification; UI-AC-17/18. |
| Simulator UI; SIM-F-012..015, SIM-T-010..013 | Separate test workbench and scenarios exist, but full authority/provenance, fixture editing, campaign/artifact and fidelity acceptance remain open. Not audited by these product screenshots. | Simulator-only controls; isolated reproducible fixtures, trace oracles and provenance; never present synthetic values as product readings. |

The legacy UI-F-006/007/010/011/012 full statuses were corrected to planned on
2026-12-05: their owner-mode and typed-history acceptance exceeds demonstrated
legacy component slices. Source metadata and changelog retain the distinction;
existing verified slices remain useful but do not establish full compliance.

## First Safety Findings

Address and regression-test these source-confirmed hazards before enabling the
affected actions; the snapshot visit did not execute mutations.

1. **Firmware target identity:** `webui/js/sections/updates.js:3-6,127-129`
   maps PC to zero then uses `|| 2`, so selecting PC sends the WC-CCU role.
   Preserve zero explicitly, reject unknown roles, verify exact target/role and
   require review before upload/activation. UI-F-013/022; UI-AC-14.
2. **Update transfer and cancellation:** `updates.js:135-143,160-164` assumes
   32768-byte chunks and resets only browser state on Cancel; the HTTP body bound
   is 4096 bytes (`shared/net/http.h`). Negotiate supported limits, reject or
   disable unsupported cancellation, and report staged versus activated/observed
   versions without false success. UI-T-009; UI-AC-14.
3. **Hydraulic check consent:** the Maximum preset includes hydraulics and sends
   immediately (`webui/js/sections/system-checks.js:6-9,46-50,69-73`). Require
   explicit preparation and scoped authorization before any hydraulic check;
   unsupported owner/backend paths stay disabled. UI-F-022; UI-AC-13.
4. **Evidence labeling:** `webui/js/components/log-list.js:53-62` shows every
   scalar under volume and treats valid time as OK, although event and telemetry
   records are not delivery outcomes. Render typed value/channel/quality and
   unknown outcome honestly. Dashboard/diagnostic code can also render a VC
   pressure field if provided; enforce hardware-capability/provenance gating, not
   a presumed installed sensor. UI-F-005/008/021; UI-T-006; UI-AC-12.
5. **Global safety access:** the global shell in `webui/index.html:11-31` has no
   persistent operation/safety strip; STOP and ABORT are in the Watering section
   (`webui/js/sections/watering.js:487-518`). Add exact-target STOP and ABORT_ALL
   access from every section with honest stale/dispatch/uncertainty states. Never
   automatically retarget an operation when the queue advances. UI-F-014/018/025;
   UI-AC-02/08/09. Maintain availability through dirty forms and dialogs.

Further source-specific acceptance work includes explicit controller-clock source
and quality instead of unlabeled browser time (`webui/js/app.js:38-56`), reviewed
manual start/arm scope (`watering.js:446-485`), typed chart tables and distinct
query failures (`history.js:413-445,509-525`), actual locale selection and draft
preservation (`i18n.js`), and bounded, capability-gated legacy actuator controls
(`control.js`). Each depends on the corresponding authoritative service; an
unsupported path must not be made operational through client-only safeguards.

## Execution Plan

### Progress: 2026-12-05

- Firmware UI now restricts the host model to its supported WC-CCU target and
  256-byte image limit, validates byte acknowledgements, requires separate
  reviews, blocks uncertain replay and explicitly disables unsupported targets
  and cancellation. The begin/activate HTTP JSON lengths were also corrected and
  verified over a socket. Production updating, device targeting and recovery remain
  open; no authenticity, physical activation or running version is implied.
- Global ABORT is available from the shell; exact-target global STOP remains
  disabled until an atomic authority-and-operation fence exists. Check presets
  now create reviewed drafts and hydraulics stay disabled pending a scoped, bounded
  service. Legacy raw energizing controls are disabled without a qualified bounded
  capability; protective off paths remain available.
- Scalar logs distinguish time/sample quality from unknown delivery outcome; VC
  pressure is suppressed without a trustworthy capability/provenance contract.
  Telemetry distinguishes failed from empty and supplies a bucket table. These
  changes are slices, not full fault/history or accessibility acceptance.
- Werror native CTest passed 225/225, including the socket update regression and
  five newly registered UI suites; four target resource gates passed with unchanged
  image sizes. Browser smoke on an uncommissioned isolated simulator visited all
  nine sections; global ABORT was visible and global exact STOP disabled. No
  physical mutation was executed. A separate mocked browser check covered 320px
  and desktop; full mobile, screen-reader, localization and hardware acceptance
  remain open. New explanatory strings are English-only.

1. **Immediate safety containment and baseline.** Address the five findings above,
   or explicitly disable affected actions until safe, without weakening backend
   fences. Map each W00-W23, L00-L08 and applicable simulator
   window and UI-F/UI-T requirement to code, supported services, missing work,
   evidence and tests. Audit legacy implemented statuses. Capture reproducible
   commissioned and uncommissioned fixtures without seeding real authority.
2. **Safe common shell and interaction.** Implement provenance, capability and
   freshness states; accessible navigation, shared errors, draft/conflict/review
   patterns and visible protective controls. Test disconnect, stale, reconnect,
   keyboard, screen reader and supported locales before adding mutation workflows.
3. **Commission and operate.** Complete W01-W11: setup, real inventory/topology,
   zone configuration and schedule/moisture forms, manual lifecycle, queue,
   targeted STOP, ABORT and deliberate recovery. Build missing owner APIs and
   safety gates first; keep unsupported actions visibly unavailable.
4. **Explain and service.** Complete W12-W18 and W21-W23: fault inbox, diagnostics,
   maintenance/tank/power, qualified history/telemetry, settings and reviewed
   backup/import/reset. Preserve known/unknown and commanded/physical evidence.
5. **Checks and updates.** Complete W19/W20 only against supported check/update
   services, with actual scoped outcomes and failure/recovery evidence. Gate
   unimplemented target roles and do not infer authenticity from integrity alone.
6. **Local and simulator interfaces.** Implement and qualify L00-L08 on the
   existing hardware; complete test workbench UI against SIM requirements in a
   separate authority domain. Resolve documented decisions before dependent work.
7. **Acceptance and status.** Run UI-AC-01..18 as applicable: real-browser
   desktop/tablet/320px, orientation/zoom, keyboard/screen reader, EN/RU,
   offline/reconnect, multi-client concurrency, negative/safety and real-service
   integration. Run fixed-display/physical tests only on qualified hardware. Record
   evidence and remaining gaps against stable requirement IDs; update source
   statuses only when their complete acceptance is met, then regenerate STATUS.

Each phase may be split into independently tested slices. Prioritize safety and
available unblocking work within the UI backlog; no ordering here authorizes
hardware expansion, new sensors, unsafe fallback, automatic operation replay,
unapproved policy, or relaxation of existing storage and firmware budgets.
