# S02 Blocked-Feature and Unsupported-Driver Register

S02 is a hard feasibility gate for the fixed parts. This register records what
could not be verified or implemented honestly, rather than fabricating success.

## BLOCKED: fault observation contract

`GET /api/v1/network` currently invokes fault observation, which can append
durable events and prune acknowledgements. This conflicts with the Web UI
no-mutation-via-GET requirement. The existing observer also treats omitted
offline or otherwise unqualified fault keys as cleared, and the 32-key durable
presence capacity is smaller than the maximum topology's possible fault keys.
Moving the callback unchanged would preserve those defects; removing it without
an independently scheduled qualified observer would stop canonical observation.

Safe closure requires source-qualified present/absent/unknown evidence, explicit
overflow and partial-write recovery behavior, serialized owner scheduling and
target integration. Fault acknowledgements currently lack occurrence identity
and idempotent request reconciliation. Recent HTTP receipts do not establish
source-observation freshness. These are open contract and qualification gaps,
not evidence that faults are clear or that a durable acknowledgement applies to
a particular recurrence.

## BLOCKED: exact datasheet verification

| Item | Status | Evidence needed |
| --- | --- | --- |
| STM32G0 Flash/SRAM exact sizes (SYS-T-017) | UNVERIFIED (planning values used) | ST product page timed out during review; vendor datasheet for G030F6/K6/K8 |
| RP2350 Flash/SRAM exact sizes (SYS-T-017) | UNVERIFIED (provisional 520 KiB / 4 MiB) | Raspberry Pi product page returned HTTP 403 during review |
| Board pin/peripheral mappings (SYS-T-001) | UNVERIFIED (see capability-matrix.md discrepancies) | Schematic confirmation of PC pressure (I2C vs ADC), LEVEL pins, M1..M6, VC alt pins, PSU timers, display interface |

## DEFERRED (not a failure of the fixed hardware)

| Item | Reason | Landed at |
| --- | --- | --- |
| CCU FreeRTOS + lwIP + Pico SDK (SYS-T-014) | Pico SDK/cyw43/lwIP and FreeRTOS now link in `wc_ccu`; WiFi credentials and on-silicon verification remain open | partial (S39) |
| STM32 LL peripheral drivers (COM-T-004) | `pc`/`vc` link the real polling USART1 driver; GPIO/I2C/TIM/ADC drivers remain hardware bring-up | partially resolved (S39) |
| Real bootloader flash (FLS-T-004) | Only a reserved 16 KiB region is allocated; recovery loader bring-up is a deployment gate | deferred per plan 7.2 |
| Tank fullness raw source (PC `LEVEL` sensor) (PC-T-007) | Resolved in S39 for the host model (PC LEVEL telemetry with WC fallback); the physical PC LEVEL sensor driver remains hardware bring-up | follow-up (hardware) |

## Unsupported-driver policy

No driver stub returns a fabricated success value. Drivers that are not yet
implemented either do not exist (feature not compiled) or return an explicit
error; there are no fake-passing HAL calls in the skeletons (SYS-T-007).

## GP-01 baseline exclusions

| Item | Status | Note |
| --- | --- | --- |
| Multi-PC (>1 PC) configuration (COM-T-001) | REJECTED (baseline) | Simulator extension only; the baseline capability validator must refuse it explicitly, never silently expand scope. |
| Automatic DST (SYS-T-004) | NOT in first release | Baseline uses valid UTC + configured fixed offset, labelled in the UI (GR-15). |
| Auto blank-node discovery (COM-T-002) | NOT REQUIRED | Offline identity programming is the complete path; discovery is bounded unicast over provisioned addresses. |

## Host toolchain note

The Arm GNU toolchain (gcc-arm-none-eabi 14.2.rel1) was installed to a
user-local prefix (`~/.local/arm-none-eabi-toolchain`) because `sudo` is not
available non-interactively. Its newlib standard headers are not auto-relocated,
so firmware builds add the relocated `usr/include/newlib` include path (see
cmake/toolchains/arm-none-eabi.cmake). A system `apt install gcc-arm-none-eabi`
produces the same binaries at `/usr` and is the preferred CI path.

## S17-S19 additions

| Item | Status | Note |
| --- | --- | --- |
| Playwright browser + mobile/keyboard acceptance (UI-T-005) | BLOCKED | Node and a locally provisioned Chromium runner are available, and scoped browser suites are recorded in the [UI plan](../plans/ui-priority-plan.md). The complete responsive, keyboard, screen-reader and locale acceptance matrix and reproducible CI provisioning remain open; native tests and smoke tests do not replace that evidence. |
| 96 file-driven YAML scenario cases (SIM-T-004) | COMPLETE (S21) | SC01-SC96 authored and passing (98 files; SC37/SC38 split PC/VC), plus SC097-SC099 end-to-end watering-loop cases |
| Target high-water-mark / interrupt-latency (SYS-T-014) | DEFERRED | host FreeRTOS stack measurements do not replace target measurements; needs hardware bring-up |
| CCU lwIP + Pico SDK boot stage 2 (SYS-T-014) | PARTIAL (S39) | `wc_ccu` now links FreeRTOS, cyw43/lwIP, the real Pico UART driver and the four-task set; HTTP/SSE/PSU/storage tasks are explicit "not wired" until silicon bring-up |
| Host FreeRTOS `configUSE_TIMERS` (SYS-T-013) | LIMITATION | V11.1.0 POSIX port hangs when the software-timer daemon starts first; host keeps `configUSE_TIMERS=0` and uses a software heartbeat monitor for stall detection |

## S31 RS-485 runtime note

The portable on-wire loop (`shared/comm/{stream_parser,node_runtime,master_runtime}.c`,
`hal/include/byte_link.h`, `hal/mcu/uart_byte_link.c`) now links into every
target image, and `pc`/`vc` `main.c` poll it through the `irr_uart_driver_t`
seam. The STM32G0 LL driver + CMSIS device/core headers are vendored
(`third_party/stm32g0/`), and a real polling USART driver
(`hal/mcu/stm32g0/uart_driver_stm32g0.c`) is pin-muxed from `requirements/input_documents/`
(PC: USART1 PA9/PA10/PA12; VC: USART1 PA2/PA3/PA1). What remains is on-wire
hardware verification: the driver is unverified on silicon, runs on HSI16
(no PLL), and has no measured DE-turnaround timing (COM-T-004).

## S39 resolutions and remaining gates

| Item | Status | Note |
| --- | --- | --- |
| WebUI minify/gzip acceptance (UI-T-003) | RESOLVED | `test_webui_serve` builds the dist tree with `tools/minify.py`, serves it through the shared host static helper, and checks gzip + the `..` traversal guard |
| CCU dynamic heap on STM32G0 (SYS-T-017) | RESOLVED | `pc`/`vc`/`wc_psu` use static allocation only (`configTOTAL_HEAP_SIZE=0`, no `heap_4.c`); idle/timer hooks in `hal/mcu/freertos/static_memory.c` |
| PC LEVEL tank source (PC-T-007) | RESOLVED (host) | `PcState.level_ml/level_valid` round-trips over `IRR_MSG_TELEMETRY`; the WC projection uses it and falls back to `tank_*_ml` when stale. Real PC LEVEL sensor driver remains hardware bring-up |
| `IRR_RECUR_MONTHLY` (WC-F-003) | RESOLVED | Shared scheduler supports monthly day-of-month (clamped to month end); per-zone schedules bind when authored, legacy global schedule remains the fallback |
| `/config/zones/retype` (UI-F-004) | RESOLVED | Line network type (`line`/`trunk`/`pyramid`) is modeled, serialized, editable, and reflected in `/config/zones` |
| Zone persistence (FLS-T-012) | RESOLVED (host) | Two-slot zone region with CRC24; torn writes keep the previous set; a valid region suppresses legacy seeding |
| Comm load check-run (COM-T-011) | RESOLVED (host) | Check id 6 evaluates the real wire budget for 32 VC / 115200 and records poll/lease/utilization |
| Sim driver faults (FLT-T-003) | RESOLVED (host) | Per-node RX overrun, DE turnaround, teardrop and ADC latency, exposed via `POST /topology/driver-faults` |
| SD long-term history + streaming export (FLS-T-011) | RESOLVED (host) | 144000-slot ring (100 days at 1/min) and chunked export; host SD substitute is byte-addressable, real SD needs block-aware history |
| WiFi provisioning flow | RESOLVED (portable) | Credential state machine, `/config/network`, LED priority and URL/QR placeholder; radio/OLED/LCD/buzzer/button drivers remain hardware gates |
| CCU Phase C silicon verification (SYS-T-014) | OPEN | The four-task image builds with a real Pico UART driver; HTTP/SSE, PSU UART protocol and durable storage remain explicit "not wired" tasks until credentials/pins/media are confirmed |
| CCU UART pin map (COM-T-004) | OPEN | Driver uses UART1 GP8/GP9 + DE GP7 (chosen defaults); confirm against the CCU schematic |
| Real SD block layer (FLS-T-004) | OPEN | Host substitute uses erase_size 1; the real SD medium needs a block-aware history/index layer |
| VC record/config_store trim (FLS-T-002) | DEFERRED | `record.c`/`config_store.c` stay linked for `irr_vc_selfcheck`'s identity commit path (compile-level reservation) |

## UI plan open gates (working tree)

| Item | Status | Note |
| --- | --- | --- |
| Whole-configuration import commit (WUI-19) | OPEN | Read-only validation, a bounded diff, canonical export and a wired staged-generation commit with CAS/durable COMMIT exist: the owner preflights projections/loop transactions, disarms, writes one rebind WAL, commits, then publishes in one owner step and freezes authority on post-commit failure. Irrigation reset (empty-set atomic commit deleting zones while preserving network/history/budget/counters/highwater) exists; the backup contract is intentionally the commissioned zone set only (network/time/credentials/history/budget/line-enables/counters excluded); network/provisioning reset is absent; a two-step UI review/apply workflow with a frozen-document single POST exists but lacks browser/two-client qualification. The host/simulator body cap was raised to 32 KiB so a full 36-zone document round-trips; larger bodies still receive 413. The export identity is an unkeyed content digest, not authentication. |
| Operations filters and export (WUI-21) | PARTIAL | Strict server filters and a History filter form exist, with bounded-projection and retained-gap disclosure. Range filters use recorded `accepted_us` (`utc:false`), not civil time. Export remains unfiltered, without all-page validation or formula-safe CSV; URL/query persistence and the Logs handoff are absent. |
| Telemetry catalog and range metadata (WUI-22) | PARTIAL | Typed catalog/coverage/bucket bounds, rolling ranges and bounded bucket continuation exist. The simulator sensor ring now reports capacity/retained/wrap counters (legacy unknown fallback); capacity is shared and the wrapped true path is untested. Calendar Day/Week/Month/Year ranges are implemented with a valid clock and fixed offset; bounded sensor multi-series (1–4 shared-range lanes) exists; retired identities, calibration revisions and multi-series downloads remain unsupported, and browser acceptance is pending. |
| Telemetry graph/download views (WUI-23) | PARTIAL | Graph/table and export exist; observation start/stop, scale, offline/retired selection and full browser acceptance remain open. |
| Debug fault acknowledgement/reset (WUI-24) | OPEN | Typed read-only fault details, retained-ID lookup and bounded durable informational acknowledgements exist (operation-journal ACK/CLEAR, 32 entries, observation-based pruning, exact-key API/UI, never safety-suppressing). Fault IDs/severity/age, historical cleared/requalified evidence and a declared diagnostic counter reset are absent. |
| Offline deployment qualification (WUI-26) | OPEN | Offline-asset audit and a fresh target size gate pass (wc_ccu flash 8%, RAM 62%). Deployment is explicitly local/LAN-only with trusted Host/Origin/Fetch-Metadata checks and LAN opt-in, but no authentication, sessions, CSRF token or TLS; loopback/Origin is not authentication. Static MIME covers HTML/CSS/JS only; a real empty-cache/offline browser run and full DOM/storage audit are open. |
| Simulator fixture authority (WUI-31) | OPEN | Client-side freshness/generation fencing and provenance labels exist; the simulator API supplies no revision/sequence or provenance, so backend authority and multi-client out-of-order acceptance remain unimplemented. |

| Canonical events/usage (WUI-20) | PARTIAL | Durable journal events cover fault raised/cleared/acknowledged with a paged read-only API and a separate Canonical events UI view; severity is still `unknown`, operation/config links exist (operation id / committed revision), check links and per-zone/per-plant contribution links are absent; canonical usage is a deduplicated retained-terminal-event subtotal (64-event ring), not total consumption, and recovered terminals are not emitted; event/presence capacity overflow must be shown as a retention gap. |

| Live manual IRG (WUI-14) | PARTIAL | Configured-dose manual Start with a frozen idempotency key, reviewed dialog, bounded polling, terminal volumes, STOP and queued cancellation is implemented through the existing owner admission path. Grouped/multi-line actuation and a terminal-ambiguity acknowledgement workflow are absent; browser acceptance is not run. |

| Calibration campaigns (WUI-13) | PARTIAL | Per-sensor operator calibration with durable revisions, zone calibration references and a Watering capture UI exist; own-VC capture qualification exists. Schema 6 and policy v4 support a campaign elapsed cap measured from the first dose using boot-local monotonic time. It gates subsequent moisture admissions, not active physical delivery; after reboot a recovered campaign's age is unknown and an enabled cap fails closed. Soak remains conservative before the terminal transition. The civil explain representation is not authoritative and the current owner reports enabled-cap runtime evidence unavailable; authoritative live elapsed presentation, an operator rearm endpoint, explicit fallback presenter and browser acceptance remain open. |

| Home weather (WUI-15) | SCOPED OUT | Home environment is local VC evidence only, with validity/source/age labels and no weather or forecast claim; external weather and forecasts are intentionally not integrated. |

| Telemetry graph interactions (WUI-23) | PARTIAL | View-only pan/zoom/reset/cursor with keyboard/buttons exists and never refetches; downloads remain committed-query scoped. No 60s Now source, multi-parameter catalog picker, per-reading timestamps, multi-series download, raw-sample export or real-browser/screen-reader acceptance. |
