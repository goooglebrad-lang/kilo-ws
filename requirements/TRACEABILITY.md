# Requirements Traceability

Maps every legacy/planning identifier to its new requirement ID, or marks it
"retired". Old IDs are never deleted; they remain as `Trace:`/origin metadata on
the new blocks.

- `GR-*` proposed requirements → redistributed new IDs (normative text moved).
- `GS-*` acceptance scenarios → the new IDs they verify (kept as evidence).
- `D-*` decisions → new ID, or "retired" (frozen in `docs/capability-matrix.md`).
- `CP-*` commissioning parameters → "retired" (register; referenced as gates).
- `GP-*` modernization items → new IDs (the `Task:` owner).
- `Task N` executable tasks → new IDs.
- `F-*` audit findings → new IDs (the `blocked`/`planned` owner).

## GR-01…GR-48 → new ID

| Old | New ID | | Old | New ID |
| --- | --- | --- | --- | --- |
| GR-01 | SYS-T-001 | | GR-25 | SYS-T-007 |
| GR-02 | SYS-T-002 | | GR-26 | WC-T-005 |
| GR-03 | COM-T-001 | | GR-27 | WC-T-006 |
| GR-04 | COM-T-002 | | GR-28 | PC-F-001 |
| GR-05 | SYS-F-001 | | GR-29 | SYS-F-003 |
| GR-06 | SYS-T-003 | | GR-30 | SYS-F-004 |
| GR-07 | COM-T-003 | | GR-31 | SYS-T-008 |
| GR-08 | COM-T-004 | | GR-32 | SYS-T-009 |
| GR-09 | WC-F-001 | | GR-33 | SYS-T-010 |
| GR-10 | WC-F-002 | | GR-34 | SYS-T-011 |
| GR-11 | WC-T-001 | | GR-35 | UI-T-001 |
| GR-12 | WC-T-002 | | GR-36 | SYS-T-012 |
| GR-13 | WC-T-003 | | GR-37 | UI-F-001 |
| GR-14 | WC-F-003 | | GR-38 | UI-F-002 |
| GR-15 | SYS-T-004 | | GR-39 | UI-T-002 |
| GR-16 | SYS-F-002 | | GR-40 | UI-F-003 |
| GR-17 | SYS-T-005 | | GR-41 | SYS-F-005 |
| GR-18 | WC-F-004 | | GR-42 | SIM-T-001 |
| GR-19 | WC-F-005 | | GR-43 | SIM-T-002 |
| GR-20 | PC-T-001 | | GR-44 | SIM-T-003 |
| GR-21 | WC-T-004 | | GR-45 | FLT-T-001 |
| GR-22 | SYS-T-006 | | GR-46 | SIM-T-004 |
| GR-23 | PC-T-002 | | GR-47 | SYS-T-014 |
| GR-24 | PC-T-003 | | GR-48 | SYS-T-013 |

## GS-01…GS-46 → verified new IDs

| Old | New IDs | | Old | New IDs |
| --- | --- | --- | --- | --- |
| GS-01 | SYS-T-001, SYS-F-002 | | GS-24 | SYS-F-001, SYS-T-006, SYS-T-007 |
| GS-02 | SYS-T-001, SYS-T-002 | | GS-25 | PC-T-002, SYS-T-007 |
| GS-03 | COM-T-001, COM-T-003, COM-T-004 | | GS-26 | PC-T-003, SYS-T-009 |
| GS-04 | COM-T-002, SYS-T-008 | | GS-27 | WC-T-005 |
| GS-05 | SYS-T-003, PC-T-001, SYS-T-010 | | GS-28 | WC-T-005, WC-T-006 |
| GS-06 | SYS-T-003, COM-T-003 | | GS-29 | SYS-T-002, PC-F-001 |
| GS-07 | SYS-T-002, SYS-F-001, UI-F-002 | | GS-30 | SYS-T-007, SYS-F-003 |
| GS-08 | COM-T-003, COM-T-004, SYS-T-006 | | GS-31 | SYS-F-004, SYS-T-009 |
| GS-09 | WC-F-001, PC-T-001, SYS-T-010 | | GS-32 | SYS-T-008, UI-T-002 |
| GS-10 | WC-F-002, WC-T-001 | | GS-33 | SYS-T-009 |
| GS-11 | WC-F-002, WC-T-003 | | GS-34 | SYS-T-010, UI-T-001 |
| GS-12 | SYS-T-002, WC-T-003 | | GS-35 | SYS-T-011, UI-T-001 |
| GS-13 | WC-T-002, WC-T-003, SYS-T-004, SYS-T-005 | | GS-36 | SYS-T-011, UI-T-001 |
| GS-14 | WC-T-001, WC-T-002, SYS-T-007 | | GS-37 | SYS-T-002, SYS-T-012 |
| GS-15 | WC-F-003, SYS-T-004 | | GS-38 | UI-F-001, UI-F-003 |
| GS-16 | SYS-T-004, SYS-F-002 | | GS-39 | UI-F-002 |
| GS-17 | WC-F-003, SYS-T-013 | | GS-40 | COM-T-004, SYS-F-002, UI-T-002, SIM-T-001 |
| GS-18 | COM-T-002, SYS-T-005, SYS-T-008 | | GS-41 | COM-T-002, SYS-F-005 |
| GS-19 | SYS-T-005, SYS-T-009 | | GS-42 | SIM-T-002 |
| GS-20 | WC-F-004, WC-F-005 | | GS-43 | SIM-T-003 |
| GS-21 | WC-T-003, WC-T-004 | | GS-44 | FLT-T-001 |
| GS-22 | PC-T-001, SYS-T-010 | | GS-45 | SIM-T-004 |
| GS-23 | PC-T-001, SYS-T-006, PC-T-002, PC-T-003, SYS-T-007 | | GS-46 | SYS-T-014 |

## D01…D15 → new ID / retired

| Old | Destination |
| --- | --- |
| D01 | SYS-T-001 (role selection) |
| D02 | SYS-F-003 (four self-test domains) |
| D03 | WC-F-002, WC-T-001 (soil-sensor binding only) |
| D04 | WC-T-005 (PC=PWR1, VC=PWR2 verified before rail control) |
| D05 | retired — `docs/capability-matrix.md` + CP-01 (pin map) |
| D06 | WC-T-001 (1-Wire soil sensor feasibility) |
| D07 | SYS-T-007, VC-F-001 (advertise only supported diagnoses) |
| D08 | PC-T-002 (agreement check vs hydraulic anomaly) |
| D09 | PC-T-003 (bounded reserve attempt) |
| D10 | WC-F-001 (group target from plant count) |
| D11 | PC-F-001 (separate refill/prime/drain) |
| D12 | SYS-T-011 (≥100-day retention budget) |
| D13 | WC-T-006 (honest charge-state reporting) |
| D14 | SYS-F-002 (separate readiness/reachability/UI connectivity) |
| D15 | SYS-T-008 (WC owns commissioned revision; PC owns standalone) |

## CP-01…CP-20 → retired (commissioning register)

All CP items remain the commissioning register (`docs/capability-matrix.md`
§"Frozen decisions"); they are verification gates referenced by the relevant
`T` requirements, not standalone requirements. They are collectively retired.

## GP-01…GP-40 → new ID

| Old | New ID(s) | | Old | New ID(s) |
| --- | --- | --- | --- | --- |
| GP-01 | SYS-T-001, SYS-T-008 | | GP-21 | WC-T-013 |
| GP-02 | SIM-T-004 | | GP-22 | SIM-T-002 |
| GP-03 | SYS-T-003 | | GP-23 | SIM-T-003 |
| GP-04 | WC-T-007 | | GP-24 | FLT-T-001 |
| GP-05 | UI-T-003 | | GP-25 | WC-T-014 |
| GP-06 | SYS-T-004 | | GP-26 | COM-T-013 |
| GP-07 | WC-F-003 | | GP-27 | FLS-T-006 |
| GP-08 | WC-T-001 | | GP-28 | FLS-T-007 |
| GP-09 | FLS-T-003 | | GP-29 | UI-F-001 |
| GP-10 | FLS-T-004 | | GP-30 | WC-F-006 |
| GP-11 | FLS-T-005 | | GP-31 | WC-T-015 |
| GP-12 | WC-T-003 | | GP-32 | SYS-T-012 |
| GP-13 | COM-T-006 | | GP-33 | PC-T-008 |
| GP-14 | VC-T-004 | | GP-34 | SYS-T-013 |
| GP-15 | COM-T-004 | | GP-35 | UI-T-005 |
| GP-16 | COM-T-003 | | GP-36 | SIM-T-004 |
| GP-17 | COM-T-001 | | GP-37 | SYS-T-014 |
| GP-18 | SYS-T-002 | | GP-38 | SYS-T-014 |
| GP-19 | WC-T-010 | | GP-39 | WC-F-004 |
| GP-20 | PC-T-001 | | GP-40 | WC-F-005 |

## Task N → new ID

| Task | New ID | | Task | New ID |
| --- | --- | --- | --- | --- |
| Task-1 | UI-T-003 | | Task-11 | WC-F-001 |
| Task-2 | SYS-T-017 | | Task-12 | FLS-T-012 |
| Task-3 | COM-T-014 | | Task-22 | WC-T-016 |
| Task-6 | SYS-T-017 | | Task-23 | FLS-T-011 |
| Task-7 | WC-T-010 | | Task-25 | PC-T-007 |
| Task-8 | FLT-T-003 | | Task-27 | SYS-T-014 |
| Task-9 | COM-T-011 | | | |
| Task-10 | WC-F-003 | | | |

## F01…F45 (audit findings) → new ID

| Finding | New ID | | Finding | New ID |
| --- | --- | --- | --- | --- |
| F01 | SYS-F-001 | | F24 | SIM-T-004 |
| F02 | SYS-T-003 | | F25 | SIM-T-003, FLT-T-004 |
| F03 | COM-T-003 | | F26 | SYS-T-014 |
| F04 | COM-T-004 | | F27 | PC-T-003, SYS-T-013 |
| F05 | COM-T-003 | | F28 | PC-T-003 |
| F06 | SYS-T-001 | | F29 | WC-F-003 |
| F07 | WC-T-001, WC-F-002 | | F30 | SYS-T-004 |
| F08 | SYS-T-005 | | F31 | WC-T-002, WC-T-003 |
| F09 | SYS-T-001 | | F32 | SYS-T-008 |
| F10 | PC-T-001 | | F33 | WC-F-001 |
| F11 | SYS-T-010 | | F34 | COM-T-001, COM-T-002 |
| F12 | SYS-F-003, WC-F-006 | | F35 | WC-T-005 |
| F13 | SIM-T-003 | | F36 | SYS-T-002, WC-F-006, PC-F-001 |
| F14 | UI-F-001, UI-T-003 | | F37 | WC-T-003, WC-T-004 |
| F15 | UI-F-001 | | F38 | UI-F-002 |
| F16 | UI-T-002 | | F39 | FLS-T-006, SYS-T-010 |
| F17 | SYS-T-012 | | F40 | FLS-T-007 |
| F18 | UI-T-001 | | F41 | SIM-T-002 |
| F19 | SYS-T-009 | | F42 | FLT-T-004 |
| F20 | FLS-T-007 | | F43 | FLT-T-004, SYS-T-006 |
| F21 | SYS-T-008 | | F44 | SYS-T-009 |
| F22 | WC-T-014 | | F45 | SIM-T-004 |
| F23 | SIM-T-001 | | | |
