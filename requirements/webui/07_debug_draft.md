# 07. Debug Screen - Diagnostics And Firmware Updates (Draft)

Status: **planned design, not implementation evidence**. This screen completes
the approved primary navigation. It inherits the shared shell from
`01_main_draft.md` and the evidence, safety, revision and accessibility contracts
in `screen-specification.md`. Example values are illustrative, never defaults.

## 1. Common Description

Screen 07 opens from `S01.NAV.DEBUG`. It reuses `S01.HDR` unchanged and
`S01.NAV` with Debug active. Only the brand is interactive in the header.
Shared STOP dispatches immediate global `ABORT_ALL` without confirmation and
remains available above dialogs, keyboards and scrolling content. It is the
only Web UI stop action; no exact-operation Stop is added here.

The content has two secondary views: **Diagnostics** and **Firmware updates**.
Selection changes presentation only, not control authority. Debug is not a
simulator, a safety bypass, an authentication role or permission to write raw
hardware registers. Product firmware never exposes world editing, synthetic
readings, fault injection, simulation time controls or arbitrary API execution.

### 1.1 Diagnostics

The device selector identifies actual WC-CCU, WC-PSU, PC or VC hardware by
stable identity, role and capability; its current address is metadata, not
identity. Show actual hardware/firmware, boot/reset reason, monotonic uptime,
link state, source age and quality. Preserve offline devices as stale evidence.

Diagnostic groups expose supported communication counters, sensor evidence,
power rails, resource/service counters and storage/owner evidence. Requested,
acknowledged, electrically reported and hydraulically observed states remain
separate. No VC pressure/position sensor or mechanical closure is invented.
Resource percentages require a declared denominator, service/reset epoch and
qualified model; unsupported is distinct from unknown.

Fault detail distinguishes active condition, acknowledgement, clearance,
requalification and armed/suspended state. Acknowledgement never re-enables
watering. Advanced settings link to the selected device's Configuration view;
detailed system checks link to Status 03. Retained-operation lookup is read-only
and shares the strict historical evidence validator with Logs/History.

An explicit diagnostic-counter reset is permitted only for declared resettable
statistics, after a scoped review and audit. Lifetime safety/service counters,
historical identities and records are protected. A timeout reconciles the
original request; no blind reset retry or automatic recovery is performed.

### 1.2 Firmware Updates

Updates live here, not in Configuration or a new top-level destination. The
workflow is: select actual target -> choose compatible image -> review staging
-> bounded acknowledged transfer -> integrity result -> separate activation
review -> reconnect -> observe running identity/version.

- WC-CCU and WC-PSU are separate targets. A WC image never implies both are
  updated; unsupported PSU transport/recovery is explicitly unavailable.
- PC/VC selection names the actual serial/hardware target, not merely its role
  or mutable address. A session binds target and image and cannot silently move.
- The service validates manifest/role/hardware/protocol/version, declared size,
  negotiated body/chunk limits and actual capacity. File extension is not proof.
- Show sufficient-power, exclusive-owner, safe-output and recovery prerequisites.
  Missing mandatory gates block staging/activation. TEST/Debug bypasses nothing.
- Progress means bytes acknowledged by the service, not bytes read by the browser.
  Fully transferred does not mean integrity verified; CRC is not authenticity.
- Activation is a separate reviewed action on a complete compatible verified image.
  Accepted activation and lost contact are not proof that new firmware is running.
- Cancellation/abandonment of staging is offered only for supported phases and
  affects the upload session, not irrigation. Never label clearing a local file
  as server cancellation. Global STOP remains the irrigation safety action.
- Interrupted transfers reconcile the existing session/acknowledged offset before
  any new transfer. Resume/rollback are never promised without actual support.
- Reconnect validates actual device identity, boot and running version. Old or
  unavailable version means incomplete/unknown, with approved recovery guidance.
  Never automatically reactivate or re-arm after update.

### 1.3 Shared States

Loading, no devices, unsupported capability, invalid data, stale data, offline,
busy, rejected, conflicting revision and uncertain outcome are distinct states.
Ordinary mutations require fresh authoritative evidence; offline may attempt
global STOP but cannot promise delivery. Cached views remain inspectable.
Dialogs default to Cancel, preserve drafts and allow safety access without
background click-through. Local assets/help and English/Russian fallback apply.

## 2. View Draft

### 2.1 Diagnostics View

```text
+--------------------------------------------------------------------+
| TIS | Connected | WARN | controller date/time                        |
+--------------------------------------------------------------------+
| Debug  [Diagnostics] [Firmware updates]                              |
| Device [WC-CCU / serial ...]  Hardware ... Firmware ...              |
| Boot ... | uptime ... | source age ... | quality ...                 |
| Link ... | counters ... | storage/authority ...                      |
| Sensor / rail / peripheral | observed value | unit | quality | age   |
| Fault ... [Evidence / acknowledge] [Retained operation lookup]        |
| [Advanced settings -> cfg] [Detailed checks -> status]                |
| [Reset declared diagnostic counters...]                             |
+--------------------------------------------------------------------+
| control | status | cfg | logs | history | DEBUG | STOP                |
+--------------------------------------------------------------------+
```

### 2.2 Firmware View

```text
+--------------------------------------------------------------------+
| TIS | Connected | system status | controller date/time               |
+--------------------------------------------------------------------+
| Debug  [Diagnostics] [Firmware updates]                              |
| Role [WC-CCU / WC-PSU / PC / VC] Device [actual serial]              |
| Running version ... Hardware ... Recovery support ...                |
| [Choose image] Manifest ... Size ... Compatibility ...               |
| Power / exclusive ownership / safe-output gates ...                  |
| [Review staging] Acknowledged bytes ... / ...                        |
| Integrity: not yet verified | Authenticity: supported/unsupported     |
| [Review activation] [Cancel staging if supported] [Reconcile]         |
| Session ... Phase ... Observed running version ...                   |
+--------------------------------------------------------------------+
| control | status | cfg | logs | history | DEBUG | STOP                |
+--------------------------------------------------------------------+
```

## 3. Detailed Description

### 3.1 Identifier Index And Element Contracts

| ID | Element / purpose | Source / behavior | Availability / failure |
| --- | --- | --- | --- |
| `S07.VIEW` | Diagnostics / Firmware updates | Secondary view selector; URL preserves target/context | Navigation only; cached views stale offline |
| `S07.DIAG.TARGET` | Device selector | Stable identity, role, hardware, current address | No fabricated devices; missing identity blocks writes |
| `S07.DIAG.IDENTITY` | Identity / boot / version / uptime | Actual diagnostic projection | Unknown/unsupported/stale distinguished |
| `S07.DIAG.EVIDENCE` | Link, sensors, power, storage and counters | Typed observations with units, source, quality, age, epochs | Command echo never physical proof |
| `S07.DIAG.FAULT` | Fault evidence / acknowledge | W12-W13 scoped registry and readback | Awareness only; no clearance or re-arm implication |
| `S07.DIAG.LOOKUP` | Retained-operation lookup | W17 read-only authority-bound record lookup | Typed absence distinct from unavailable storage |
| `S07.DIAG.RESET` | Reset diagnostic counters | W23 exact resettable scope review and audit | A/C; protected lifetime counters immutable |
| `S07.DIAG.CFG` | Advanced settings | W21 in Configuration 04, selected device retained | Navigation; dirty draft review |
| `S07.DIAG.CHECKS` | Detailed system checks | W19 in Status 03 | Navigation only; never launches a check |
| `S07.FW.TARGET` | Role / actual device | WC-CCU, WC-PSU, PC or VC capability | Unsupported targets explained; locked to live session |
| `S07.FW.IMAGE` | Choose image / manifest | Untrusted bounded local image and compatibility validation | Invalid/mismatched image never activated |
| `S07.FW.GATES` | Power, safe outputs, ownership, recovery | Authoritative service prerequisites | Unknown/failed mandatory gate blocks action |
| `S07.FW.STAGE` | Review staging | W20/W23 reviewed target/image -> session | One intent; negotiate limits, no blind replay |
| `S07.FW.PROGRESS` | Bytes / integrity / phase | Service ACK and verification evidence | Interrupted/uncertain not success |
| `S07.FW.ACTIVATE` | Review activation | Separate W23 confirmation on verified staged image | Accepted != observed new running version |
| `S07.FW.CANCEL` | Cancel staging | Supported upload-session cancellation only | Unsupported/unsafe phases unavailable with reason |
| `S07.FW.RECONCILE` | Reconcile | Read existing session/target/version | No upload, activation or re-arm replay |
| `S07.FW.RESULT` | Observed version / recovery | Actual post-reboot identity, boot and version | Incomplete/unknown with guidance on mismatch/loss |

### 3.2 Traceability And Acceptance

Diagnostics maps to W12-W13/W17 and UI-F-008/UI-F-019/UI-F-021. Firmware maps
to W20 and UI-F-013/UI-F-022. Shared reviews map to W23. UI-T-002/UI-T-006
through UI-T-009 apply. Existing W identifiers remain interaction-contract IDs,
not top-level navigation numbers. UI-AC-10, UI-AC-14, UI-AC-15 and UI-AC-24
cover the planned acceptance; no implementation or hardware qualification is
claimed by this draft.

Verify wrong role/hardware/image size, unqualified PSU path, insufficient power,
busy owner, negotiated chunk limits, delayed/lost ACK, interrupted staging,
unsupported cancellation, separate activation review, reconnect to wrong device,
old version after reboot, stale diagnostics, protected counters, keyboard focus,
offline local help and safety access across all sheets.

### 3.3 Remaining Dependencies

| Label | Dependency | Required treatment |
| --- | --- | --- |
| 07-OP1 | Actual target update transports and recovery, especially PSU | Capability-gated; no unsupported delivery/rollback promise |
| 07-OP2 | Manifest trust, authenticity and version compatibility policy | Service-owned, explicitly reported; integrity alone insufficient |
| 07-OP3 | Transfer/session bounds, cancellation phases and recovery deadlines | Negotiate actual limits; qualify on target, do not invent constants |
| 07-OP4 | Supported diagnostic metrics/reset scopes and retained lookup | Typed service schema, provenance and protected counters required |

## 4. Full Screen States

1. **Connected diagnostics:** selected actual device, fresh evidence, explicit
   fault scope; settings/check links preserve identity without issuing commands.
2. **Staging:** target/image locked, acknowledged bytes advance only on service
   ACK; activation unavailable until verification and fresh gates pass.
3. **Activation/reconnect:** report accepted then reconnecting; only observed
   matching identity/version establishes success; automation is not auto-armed.
4. **Offline or unsupported:** cached evidence visibly stale; ordinary actions
   unavailable with reasons; unsupported PSU path not a fake upload control;
   global STOP available with honest delivery/uncertainty reporting.
