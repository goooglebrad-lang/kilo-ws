# S02 Memory and Bootloader Partition Plan

Flash/SRAM sizes are planning values (plan section 4.4); exact datasheet
confirmation is UNVERIFIED (ST product page timed out, Raspberry Pi page HTTP
403 during review). The partition below reserves a recovery-loader region and a
configuration region ahead of the application image.

## STM32G0 (VC/PSU/PC)

| Region | VC (G030F6) | PSU (G030K6) | PC (G030K8) |
| --- | --- | --- | --- |
| Total flash | 32 KiB | 32 KiB | 64 KiB |
| Bootloader/recovery reserve | 0x08000000..0x08003FFF (16 KiB) | same | same |
| Application | 0x08004000..0x080077FF (14 KiB) | same | 0x08004000..0x0800F7FF (46 KiB) |
| Config reserve | 0x08007800..0x08007FFF (2 KiB) | same | 0x0800F800..0x0800FFFF (2 KiB) |
| SRAM | 8 KiB @ 0x20000000 | same | same |

## RP2350 (CCU)

| Region | Size |
| --- | --- |
| XIP flash | 0x10000000, 4 MiB (provisional) |
| SRAM (flat view) | 0x20000000, 512 KiB (520 KiB banked) |

## S02 measured usage (FreeRTOS skeleton, heap_4 = 4096 B)

| Target | Flash used | RAM used | SRAM headroom |
| --- | --- | --- | --- |
| pc | 5364 B / 46 KiB (11.4%) | 4512 B / 8 KiB (55.1%) | 44.9% |
| wc_psu | 5364 B / 14 KiB (37.4%) | 4512 B / 8 KiB (55.1%) | 44.9% |
| vc | 5364 B / 14 KiB (37.4%) | 4512 B / 8 KiB (55.1%) | 44.9% |
| wc_ccu | 148 B / 4 MiB (~0%) | 0 B / 512 KiB (0%) | placeholder (no FreeRTOS yet) |

## Resource headroom notes

- The 20% SRAM-headroom gate is satisfied by the skeleton, but the skeleton's
  RAM is dominated by the FreeRTOS heap (4096 B in .bss). The final design moves
  to static allocation (plan 4.4), which will change the split; re-measure when
  application logic lands (S09-S12).
- STM32G0 has no normal-operation heap requirement in the final design; the
  skeleton uses heap_4 only to prove linkability.
- The config reserve (2 KiB) is a provisional number to be reconciled with the
  real sector layout once the bootloader and config codec (S05/S07) are defined.

## S39 measured usage (static allocation on STM32G0, S39)

| Target | Flash used | RAM used | SRAM headroom |
| --- | --- | --- | --- |
| pc | 11888 B / 46 KiB (25%) | 3324 B / 8 KiB (40%) | 59% |
| wc_psu | 8700 B / 14 KiB (60%) | 2828 B / 8 KiB (34%) | 65% |
| vc | 11280 B / 14 KiB (78%) | 3316 B / 8 KiB (40%) | 59% |
| wc_ccu | 310788 B / 4 MiB (7%) | 288292 B / 512 KiB (54%) | 45% |

STM32G0 no longer links `heap_4.c` (`configTOTAL_HEAP_SIZE=0`); the RAM figures
include the 1024 B application stack + 512 B idle + 512 B timer static stacks.
