# RS-485 Node Runtime — Implementation Plan

Goal: one portable C11 **node runtime** that implements the full on-wire command
loop

```
RX bytes → stream parser (resync) → link frame unpack (CRC/session/seq)
        → dispatch (HELLO/OPEN/CLOSE/STATUS → irr_vc_command / irr_pc_start …)
        → core step → encode → TX bytes
```

shared verbatim between the MCU firmware (`controllers/*/main.c`) and the host
simulator. The only thing that differs is the byte link it sits on: a real
STM32 UART + RS-485 DE on target, and the virtual `irr_bus_t` (plus fault
injection) in the simulator.

## Status

- **Phase A — DONE.** `byte_link`, `stream_parser`, `node_runtime`,
  `master_runtime`, `bus_byte_link`, `vc_node`, `pc_node` (+ PC command
  messages) landed; `Rs485Network` now runs its VC nodes through `node_runtime`;
  tests `test_node_runtime`, `test_rs485_runtime`, `test_pc_node` pass.
- **Phase B — DONE (portable + polling driver).** `pc`/`vc` `main.c` run the
  real poll loop (`irr_node_tick` → `irr_pc_step`/`irr_vc_step`) through the
  `irr_uart_driver_t` seam + `uart_byte_link`, with `pc_node`/`vc_node` bound;
  a mock-UART host test covers the loop. The STM32G0 LL is vendored and a real
  polling USART driver is pin-muxed from `requirements/input_documents/` (PC: USART1
  PA9/PA10/PA12; VC: USART1 PA2/PA3/PA1). Remaining: on-silicon verification,
  clock/PLL, DE-turnaround timing.
- **Phase C — PARTIAL.** `master_runtime` + `pc_node`/`vc_node` (host) and the
  portable CCU main cycle (`controllers/wc/ccu/ccu_runtime.{h,cpp}` + a ticking
  `ccu_main_task`) are done. The RS-485 bus master task, lwIP HTTP/SSE binding,
  PSU UART and storage worker remain deferred to hardware bring-up.
- **Phase D — PENDING.** Sim LL-driver fault models (UART overrun, DE timing,
  ADC latency) beyond `transport.c`'s corruption/collision injection.

## Reused (do not rewrite)

- `shared/comm/link.{h,c}` — link frame (dst/src/session/seq + CRC24) and the
  per-link supervisor (one outstanding request, retries, dedupe, terminal fence).
- `shared/comm/codec.{h,c}` + `message.h` — packed codec and the v1 catalog
  (PING/TELEMETRY/HELLO/HELLO_ACK/OPEN/CLOSE/STATUS/STATUS_ACK).
- `shared/comm/transport.{h,c}` — virtual byte-timed half-duplex bus (the sim
  wire: delivered frames, collisions, corrupt bytes, silence).
- `shared/comm/discovery.{h,c}` — serial trie → address assignment.
- `shared/comm/host_adapter.{h,c}` — standalone diagnostic CLI contract.
- `controllers/vc/vc_controller.{h,c}` / `pc_controller.{h,c}` — dispatch targets.
- `controllers/wc/ccu/wc_coordinator.{h,cpp}` — master sequencer (`WcCommand`).
- `sim/world/rs485_network.cpp` — reference: already runs one real `irr_vc_t`
  per VC over `irr_bus_t` and dispatches OPEN/CLOSE (to be refactored onto the
  runtime).

## New building blocks

1. `hal/include/byte_link.h` — `irr_byte_link_t` interface (the LL-driver seam):
   `tx`, `rx_available`, `rx_read`, `idle`.
2. `shared/comm/stream_parser.{h,c}` — incremental byte-stream framer. Frames
   have no length field, so the inter-frame idle gap is the delimiter; a partial
   frame times out and resyncs. Emits a decoded `irr_link_frame_t` or an error.
3. `shared/comm/node_runtime.{h,c}` — `irr_node_t`: drain RX → parser → address
   filter → `apply` callback → pack+queue response → TX on idle. Controller
   agnostic (the `apply` callback bridges to `irr_vc_command` / `irr_pc_start`).
4. `shared/comm/bus_byte_link.{h,c}` — `irr_byte_link_t` over `irr_bus_t`
   (host/sim); passive: the engine drives `irr_bus_step`, the link reads/writes.
5. `controllers/vc/vc_node.{h,c}` — VC binding: HELLO→HELLO_ACK(serial,role),
   OPEN/CLOSE→`irr_vc_command`, STATUS→STATUS_ACK(open). Same for PC later.

## Phases

### A — Host: runtime + sim integration (no hardware)
- Land 1–5 above; unit-test HELLO→HELLO_ACK and OPEN→STATUS→STATUS_ACK→CLOSE
  over `irr_bus_t`, plus collision/corrupt/overrun injection.
- Refactor `sim/world/rs485_network.cpp` to drive VC nodes through
  `node_runtime` (keep the `g_network` API stable for `sim_api.cpp`).

### B — Target: STM32 LL drivers + `main.c` (extends S02/S19)
- `hal/mcu/stm32g0/uart_byte_link.{h,c}`: LL UART RX ring with overrun flag,
  DE asserted before TX and released on TX-complete, `now_us` from a timer,
  `FromISR` notify.
- Rewrite `pc`/`vc`/`wc_psu` `main.c` to a control task: `irr_node_tick` →
  `irr_*_step` → watchdog progress; ISRs capture only (plan §6 task model).
- Sensor input builders (ADC pressure/coil/supply, TIM pulse capture, I2C).
- Refresh four target links + size gate.

### C — CCU on-target + master over the wire (extends S12/S19)
- Wire `WateringCoordinator` + a master runtime into `wc_ccu` (Pico SDK boot
  stage 2 + TrustZone, FreeRTOS + lwIP + cyw43 — currently deferred).
- Bind on-target HTTP/SSE to `WateringLoop` triggers so a browser command
  becomes `WcCommand` → frame → bus.

### D — Sim LL-driver models & evidence (extends S18/S19)
- Model UART RX-ring overrun, DE turnaround, ADC latency/quality, TIM capture
  as scoped `/faults` injections; refresh the resource ledger and target
  high-water/interrupt-latency measurements.

## Verification gates

- A: host unit/integration green; sanitizer clean; `/network`, `/devices`,
  `/config/zones` unchanged.
- B: four target ELFs link within regions; size gate passes; `test_vc`/`test_pc` green.
- C: end-to-end browser → CCU → bus → VC open → WC telemetry.
- D: fault-injection scenarios pass; resource ledger refreshed.


## S39 status

Phase C is compile-level on the CCU: the Pico SDK UART driver and four FreeRTOS
tasks build and pass the size gate. On-wire HTTP/SSE, PSU UART and storage
workers remain explicit "not wired" tasks until hardware bring-up. Phase D
driver faults are implemented host-side (`POST /topology/driver-faults`).
