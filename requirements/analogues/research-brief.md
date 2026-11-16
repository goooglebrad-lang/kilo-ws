# Irrigation Analogue Research Brief

Research/access date: **2026-11-14**. Status: research evidence and unapproved design recommendations, not implementation evidence or new approved normative requirements.

## Purpose and Scope

Identify proven software interaction and control patterns for the offline-first automatic plant irrigation project. Compare at least three real systems using official documentation and public source repositories, explain their operating principles, and distinguish transferable behavior from features incompatible with the frozen hardware.

The fixed project envelope is one WC comprising a Pico 2 W CCU and STM32G030 PSU, one PC with redundant primary/backup pumps, a common flow meter and four normally closed outputs, up to 32 VC soil-moisture valve controllers, and RS-485 communication. No analogue justifies adding sensors, an RTC, another pump, another processor, a gateway, or a cloud dependency. A Linux Raspberry Pi analogue is a behavioral reference, not a substitute for a Pico 2 W.

## Project Baseline Read

- [Source system description](../input_documents/system.md), sections 1-4: WC/PC/VC roles, maximum 32 VC, pyramid and trunk networks, default and PC-only configurations, browser commissioning, editable mappings, hydraulic tests.
- Source sections 5-7: diagnostics, scheduled and moisture-triggered watering, editable thresholds/calibrations, firmware updates.
- Source section 8: portable C/C++ algorithms, FreeRTOS direction, host model, manual test UI and at least 50 automated fault scenarios.
- [System functional requirements](../system/functional.md): SYS-F-001 STOP/ABORT_ALL; SYS-F-002 local autonomy and clock quality; SYS-F-003 self-test authorization/results; SYS-F-004 shutdown handshake; SYS-F-005 backup/reset.
- [System technical requirements](../system/technical.md): SYS-T-001 authority; SYS-T-002 shared hydraulic arbiter; SYS-T-003 identity/idempotency; SYS-T-004/005 clock and crash recovery; SYS-T-006/007 isolation and fault matrix; SYS-T-008/009 configuration and persistence; SYS-T-010 records; SYS-T-012 updates; SYS-T-013/014 resource and verification gates.

These requirements are the research baseline, not proof that the functions are implemented. Research does not supersede them. New details below remain proposals until incorporated through the project's decision process.

## Research Questions

| ID | Objective | Expected decision support |
| --- | --- | --- |
| AR-Q01 | Explain how requests become timed valve/pump actions | Separate trigger generation, admission, arbitration and actuation |
| AR-Q02 | Compare calendar scheduling and cycle/soak | Define subdose identity, cooldown, stop and late-start semantics |
| AR-Q03 | Determine manual/automatic conflict behavior | Prevent raw-output bypass, starvation and contradictory modes |
| AR-Q04 | Separate offline watering, local browser access and optional cloud services | Test each dependency rather than accept a marketing label |
| AR-Q05 | Verify flow/leak responses, not merely flow display | Separate telemetry, notification, electrical protection and hydraulic shutdown |
| AR-Q06 | Compare setup, diagnostics, UI, history and updates | Derive commissioning evidence, clear operator actions and recovery paths |
| AR-Q07 | Identify what cannot be transferred | Retain fixed hardware, RS-485 and bounded MCU resources |

## Method and Evidence Rules

Sources were retrieved online with `webfetch`. [The source register](sources.md) records exact URLs, relevant sections/symbols, access date and limitations. [Profiles](verified-analogues.md) provide claim-level citations. [Comparison and project answers](comparison-and-applicability.md) map findings to the current requirements.

- **E-DOC**: an explicit first-party documentation statement. It establishes documented behavior, not independently tested product behavior.
- **E-CODE**: behavior visible in fetched public source, limited to the cited version/ref and named function. No repository was built, flashed or run.
- **INFERENCE**: engineering interpretation or recommendation, not a product claim.
- **UNKNOWN**: not established in reviewed material. It does not mean the product lacks the feature.

OpenSprinkler 2.2.1(7), ESPHome sprinkler, and SIP are the three verified analogues. OpenSprinkler provides a local-first packaged controller; ESPHome provides a configurable embedded state machine; SIP provides a local web-based controller with inspectable scheduler and extension boundaries. Their similarities do not establish independence of design lineage or safety certification.

Hunter Hydrawise official support pages returned HTTP 403, and one older Hydrawise URL returned 404. No Hydrawise offline, flow-shutdown or scheduling claim is accepted from those failures. SIP is the comparable alternative, selected because its primary repository and behavior were accessible. Gardena and Rachio are not claimed to have been verified. This is a focused verified comparison, not an exhaustive commercial market survey.

Documentation and `master`/`current`/`dev` refs can change after access. ESPHome source claims use the `2026.10.2` tag where available; its current documentation is identified separately. OpenSprinkler's manual is version-labeled. SIP refs are moving `master`; no immutable archive/hash is claimed. Revalidate refs and licensing before copying source. This work recommends patterns, not code transplantation.

## Deliverables and Completion Criteria

1. Three evidence-based profiles covering principles, scheduling/soak, arbitration, offline behavior, flow faults, UI/commissioning, updates and unanswered questions.
2. A comparison matrix and explicit project gap answers, with applicability limited to software on existing hardware.
3. Concrete verification ideas for host simulation and hardware qualification, without inventing product guarantees or replacing the project's minimum 50-scenario requirement.
4. Exact citations with access date, and visible research limitations.

All authored files are confined to `requirements/analogues/`. No other requirement, source document, firmware, hardware definition or implementation status is modified by this research.
