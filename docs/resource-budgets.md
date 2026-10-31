# Resource Budgets

As-built buffer, stack and firmware budget for the communication paths. All
numbers are measured from the S39 tree (`build/target/firmware/*.size.json`)
unless marked as a compile-time bound.

## Link buffers

| Item | Bytes | Source |
| --- | ---: | --- |
| Link frame maximum | 41 | `IRR_LINK_FRAME_MAX` = 6 header + 32 codec + 3 CRC |
| Node stream parser (`irr_stream_parser_t.buf`) | 41 | one frame; parser resyncs on the idle gap |
| Node TX staging (`irr_node_t.txbuf`) | 41 | one response frame, no heap |
| Master parser (`irr_master_t`) | 41 | one request/response frame |
| RS-485 RX ring (STM32G0) | 0 | polled USART DR + 41-byte parser; no ring |
| Minimum RX ring if interrupt-driven | 82 | two back-to-back 41-byte frames |

At 115200 8N1 one byte is `10 * 1e6 / 115200 ≈ 86.8 µs`, so a 41-byte frame is
≈3.56 ms on the wire. The comm-load check (`IRR_WC_CHECK_COMM_LOAD`) evaluates
the full 32-VC discovery + poll + active cycle against the 10 s lease budget.

## FreeRTOS task stacks (STM32G0, static allocation)

The STM32G0 targets no longer link `heap_4.c` and reserve no heap
(`configTOTAL_HEAP_SIZE = 0`, `configSUPPORT_DYNAMIC_ALLOCATION = 0`).
Idle and timer tasks get static TCB/stack storage from
`hal/mcu/freertos/static_memory.c`.

| Task | Words | Bytes |
| --- | ---: | ---: |
| Application (`pc`/`vc`/`wc_psu`) | 256 | 1024 |
| Idle (`configMINIMAL_STACK_SIZE`) | 128 | 512 |
| Timer (`configTIMER_TASK_STACK_DEPTH`) | 128 | 512 |
| FreeRTOS heap | 0 | 0 |

## Firmware fit (S39)

| Target | Flash used / limit | RAM used / limit | RAM headroom |
| --- | --- | --- | --- |
| `pc` | 11888 / 47104 B (25%) | 3324 / 8192 B (40%) | 59% |
| `vc` | 11280 / 14336 B (78%) | 3316 / 8192 B (40%) | 59% |
| `wc_psu` | 8700 / 14336 B (60%) | 2828 / 8192 B (34%) | 65% |
| `wc_ccu` (RP2350, dynamic heap for lwIP/cyw43) | 310788 / 4 MiB (7%) | 288292 / 512 KiB (54%) | 45% |

The PC audit removed `scheduler`, `moisture`, `standalone` and `calibration`
from the `pc` image (they were linked only for their self-check calls); that
trim is the main flash reduction. `vc` keeps `record`/`config_store` because
`irr_vc_selfcheck` exercises the identity commit path; this is a documented
compile-level reservation, not an accidental dependency.
