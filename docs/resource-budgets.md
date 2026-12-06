# Resource Budgets

As-built buffer, stack and firmware budget for the communication paths. Historical
S39 and per-increment snapshots remain below; they are not current target-fit or
attachment claims. Compile-time bounds are identified separately.

## Latest Firmware Fit (2026-12-03)

Reconfigured and clean-built `/tmp/kilo/config-control-target`; all four resource
reports were verified against their ELFs with unchanged limits. Input hash:
`b057c6fa1305c8a1426e8f07b591fab15f6da27a0efc313db6a978770ef930b5`.

| Target | Flash used / limit | RAM used / limit |
| --- | --- | --- |
| `pc` | 16156 / 47104 B | 3788 / 8192 B |
| `vc` | 14256 / 14336 B | 3428 / 8192 B |
| `wc_psu` | 10108 / 14336 B | 2828 / 8192 B |
| `wc_ccu` | 345100 / 4194304 B | 315644 / 524288 B |

The link-loss/pinned-pages/diagnostic-lookup slice reverified these same totals and
input hash. Scalar paging has a 12288-byte response buffer and two bounded
32-entry scan structures, with two O(capacity) physical traversals per request.
This is host-only staging, not target HTTP attachment, low-latency I/O or target
stack qualification. Headless per-device link maps and browser lookup state do
not add target-linked allocations or change fixed device capacities.

The pressure/history-evidence slice reverified the same input hash and all four
image totals: only host/simulator/API/browser paths changed. Qualified scalar
export uses a fixed 4096-byte chunk buffer and 256-byte row buffer, scanning the
selected retained ring rather than staging a whole export. This does not qualify
target HTTP attachment, elapsed I/O bounds or target stack peaks. No resource
limit, persistent format, sensor capability or ring capacity changed.

The live-FIFO/deadline/queued-only-cancellation slice adds 8 B CCU flash with no
static RAM or PC/VC/PSU image growth. The host API uses a bounded 6144-byte JSON
staging buffer; it is not attached to the target HTTP stack. Queue views neither
increase the four waiting/four total-live capacities nor change persistent formats.

Manual FIFO/expiry and volatile PC replay add 572 B PC flash / 328 B RAM and
448 B CCU flash. The accepted-command cache has eight fixed 40-byte entries
plus context bookkeeping; there is no heap. The metadata-aware shared node runtime
adds one function pointer (4 B on Arm), with existing image alignment absorbing
net VC/PSU RAM growth, but shared dispatch code adds 64 B VC and 80 B PSU flash.
The VC now has only **80 B flash headroom**, down from 144 B. No limit was relaxed;
future shared-node changes must recheck this margin. Waiting FIFO capacity remains
four and durable total-live capacity remains four including active work. Static
fit does not qualify hardware stack peaks, isolation, source age or UART/DE timing.

### Prior Checkpoints

The policy-inspection/retained-ID-lookup batch reconfigured and clean-cross-built
at input hash `a7209c1a8824de67d283e6c6102c6e2fe638aebba2e186216541f2c9748aa2f6`
with all four image totals unchanged from Manual
FIFO And Replay Safety (input hash
`5ba62697be85c7c2c61f9d7bb1f5f5efc9085417b2218848ca4253e20ea19c66`).
Pure host/API/browser inspection does not wire target HTTP/media or supply measured
stack/timing proof. No VC flash was consumed by this batch; its margin stays 80 B.

The time/evidence/identity batch adds 68 B VC flash beyond the preceding
checkpoint, then leaving **144 B**. Each PC/VC task owns a 16-byte tick extension state
(plus linker alignment); PC also retains pulse-overflow evidence. No heap/cache
or hardware was introduced by that earlier batch. ELF fit does not measure stack peaks, hardware stop
latency, oscillator accuracy or UART/DE timing. See `implementing.md` for the
scoped software evidence and remaining qualification gates.

The restart-safety/live-truth slice adds 1,192 B CCU flash and 752 B static RAM;
PC/VC/PSU totals remain unchanged. OP_POLICY v2 uses 98 B versus shipped v1's
80 B, within the unchanged 128 B journal payload limit; compaction retains both.
Two-phase rebind and disabled recovery remain bounded caller-owned store state,
not evidence of qualified target storage or media latency.

The subsequent scoped-diagnostics/history-evidence host/API/browser batch was
clean-cross-built at input hash
`9b18a33881077a94b092f58073b62aa1ba1f9beebb9518f7ef65cfbb48f7bd9c` with all four unchanged
ELF totals. It does not wire these services into target HTTP or add a physical
qualification claim. Owner export remains bounded to eight records/two pages;
legacy scalar usage scans the fixed hot ring, not an unbounded merged archive.

## Link buffers

GP-05 HTTP increment (2026-11-05): `irr_http_request_t` is 5416 B on the host
and 5408 B on Cortex-M0+ (compiler symbol-size probes), 784 B more for bounded
Host/Origin/fetch-site fields. The parser limits headers to 32 / 8192 aggregate
bytes and retains a 1024-byte line buffer and 4096-byte body bound. SSE validates
at most 64 event bytes / 4096 data bytes and streams fields without its former
1024-byte staging array. Current HTTP route handlers are host-only; the context
must not be placed on the existing 1024-byte target application stack. Explicit
target storage/stack sizing and nonblocking worker integration remain GP-26/GP-34
qualification work, not implied by the unchanged firmware sizes.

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

## GP-09 configuration increment

The portable owner has a fixed 32-zone table and 121-byte version-1 payloads;
journal framing makes each transaction 136 bytes. Linear capacity is
`floor(region_bytes / 136)` transactions, including tombstones. There is no
automatic formatting, compaction, rollover, migration or new product partition.
Required callbacks validate commissioned bindings and quiesce/disarm the affected
scope before a changed record is written. Recovery never grants arming authority.

Compiler probes measure zone/snapshot/service at 160/5144/5216 B on the host
and 144/4632/4688 B on the configured Cortex-M33 toolchain. Recovery requires a
separate explicit caller-owned snapshot staging buffer, reusable outside the
published owner; do not place it implicitly on a small control-task stack.
Target `-Os -fstack-usage` probes report individual recovery/upsert/commit frames
of 760/576/160 B, excluding nested journal/callback/I/O frames. These are compiler
frame measurements, not measured RTOS stack peaks or bounded STOP latency.

The service is compiled for the CCU but not attached by target startup and is
currently dead-stripped there: linked CCU text/BSS remains 325620/296980 B and
43% configured RAM headroom. All firmware size gates pass. Allocating the owner,
staging, commissioned adapters and task stack in the product will consume the
additional budget above and requires another fit/latency check. No heap or
production storage layout was introduced by this increment.

## GP-08 moisture increment

The 2026-11-06 moisture increment measures 325620 B CCU text, 0 B data and
296980 B BSS (+576/+4320 B from GP-07), retaining 43% configured RAM headroom.
All firmware size gates pass. There are no new target heap allocations, media
partitions or durable record layouts. Additional fixed state retains qualified
sample timing, non-expiring campaign charges, conservative timing restrictions
and correlated terminal observations for each bounded policy entry.

Host/Cortex-M33 short-enum size probes measure moisture config 64/64 B, context
160/160 B, recovery evidence 56/56 B, watering entry 152/144 B, loop 14160/13568 B
and `CcuRuntime` 21256/20560 B (+4328/+4320 B from GP-07). Recovery evidence is an
owner API structure, not a raw serialized schema. Callback response time, stack
peaks, physical acquisition freshness/calibration and commissioned campaign limits
remain qualification work; explicit simulator profile limits are not defaults
for hardware. A durable transaction must couple these charges to ADMIT/results
before product restart safety can be claimed.

## GP-07 recurrence increment

The 2026-11-06 shared recurrence preview/admission increment measures 325044 B
CCU text, 0 B data and 292660 B BSS, retaining 44% configured RAM headroom.
Text grows 588 B from the GP-06 image; static state, record layouts, queue sizes
and heap requirements are unchanged. All firmware size gates pass. Preview uses
direct recurrence arithmetic (at most seven weekday checks and two candidate
attempts), not a scan proportional to an N-day interval. Admission examines at
most the one active and four queued requests. Existing missed-window catch-up
still has its independently tested bounded per-call scan budget.

Window checks reserve existing PC-stop/VC-close timeout envelopes and one full
initial permit after predecessor release. They are necessary temporal capacity,
not a proof that a requested volume can be delivered. Physical flow, prime/coast,
owner tick latency and blocking storage/bus bounds remain unqualified. No timing
constant here is promoted to a newly commissioned hydraulic safety limit.

## Storage budgets (GP-01, to be proven against CP-01/CP-16)

GP-06 clock-context increment (2026-11-06): each version-1 clock checkpoint is
76 explicitly encoded payload bytes plus 15 journal framing bytes (91 total).
Capacity is `floor(region_bytes / 91)` records in an exclusively owned,
byte-erasable, caller-supplied region. No product partition, write cadence,
endurance budget, authenticated identity, compaction or rollover is selected.
Recovery retains configuration/boot/error context but invalidates UTC authority.

Compiler object-size probes measure authority/snapshot/store at 88/88/64 B on the
host and 88/80/56 B on Cortex-M33 with short enums. `CcuRuntime` is 16928 B host
and 16240 B Cortex-M33 (+80/+72 B relative to the prior run-guard increment).
The linked CCU image is 323980 B text / 292660 B BSS (+24/+72 B), retaining 44%
configured RAM headroom; all firmware gates pass. No heap was added. Target
startup does not attach clock storage or real RTC/NTP, so dead-stripped ports
and unexercised callback/stack/I/O paths are not a complete product budget or a
bounded STOP-latency qualification. Those remain integration/measurement work.

GP-11 run-guard increment (2026-11-06): an explicit first run adds one
17-payload/32-framed-byte BOOT_RUN_GUARD after the 32-byte identity marker.
ADMIT/intent/result transactions remain 203 bytes. There is no clean-close or
generation-compaction path until complete essential state can be checkpointed.
Guard ownership is RAM-only after durable publication and is never restored by
cold replay or media-pointer matching.

Native store probes are 1768 B host / 1696 B Cortex-M0+ (+16 each); runtime
16848/16168 B (+16 each). No heap was added. CCU links at 323,956 B text (+192 B)
/ 292,588 B BSS (+16 B), retaining 44% configured RAM headroom. All image gates
pass; stack high-water, I/O/abort latency and physical isolation remain unqualified.
Other authorities, rollback/high-water and actual authority storage remain open.

GP-11 identity increment (2026-11-05): the first-record identity marker is
17 payload / 32 framed bytes, paid once per explicitly provisioned journal.
ADMIT/intent/terminal remain 110/33/60 framed bytes (203 per complete operation).
No full-region RAM copy, heap allocation or automatic destructive format is added.
The generic append can prepare its already-verified blank record range.

Native store probes measure 1752 B host / 1680 B Cortex-M0+, +16 B each;
CcuRuntime 16832/16152 B, +40 B each. CCU links at 323,764 B text (+216 B) /
292,572 B BSS (+40 B), retaining 44% configured RAM headroom. All image gates
pass. The independent authority's actual durable footprint/driver is not yet
installed, and target stack high-water, recovery latency and real media geometry
remain unqualified. An identifier is not a monotonic rollback barrier.

GP-11/GP-18 boot-safety increment (2026-11-05): at most eight retained targets
are snapshotted before classification writes. Native CcuRuntime is 16792 B host
/ 16112 B Cortex-M0+, +568 B on each ABI; store remains 1736/1664 B. No heap or
new media format was added. Snapshot/phase scans are bounded by eight targets;
logical routing checks scan at most 40 inventory entries. Existing software
stop/close bounds are reused, not claimed as measured hardware timings.

CCU links at 323,548 B text / 292,532 B BSS, +1,568/+568 B over the prior
increment, retaining 44% configured RAM headroom. All four image gates pass.
Actual stack high-water, recovery I/O latency, driver submission/completion,
session/ACK freshness and physical isolation remain unqualified. Attempt
exhaustion does not release the persistent uncertainty latch.

GP-11/GP-21 recovery increment (2026-11-05): terminal v3 uses 45 payload / 60 framed
bytes, including the store-derived unclean-recovery marker. ADMIT/intent remain
95/110 and 18/33, so complete transactions require 203 bytes. Legacy terminal
history is retained conservatively. Compaction must preserve the full-journal
latch; it is not enough to retain recent operation snapshots. Lost/erased media
still needs an independent provisioned identity and cannot be treated as recovery.

CCU links at 321,980 B text / 291,964 B BSS (44% configured RAM headroom).
No new heap allocation; target stack depth, recovery latency, real media timing
and physical isolation remain unqualified. Prior increment sizes below are
historical observations, not the latest image footprint.

GP-09/GP-11/GP-18 durable-binding increment (2026-11-05): ADMIT v2 uses a 95-byte
payload / 110-byte framed journal record, versus the v1 62/77-byte format. Intent
and terminal remain 33 and 59 framed bytes, so a complete three-record operation
requires 202 bytes before any future checkpoint/compaction overhead. Positive
reservation evidence is not a shared-budget barrier; runtime currently records
zero. V1 recovery and legitimate mixed histories remain supported.

Compiler probes report native admission context 96 B and zone binding 24 B on
host and Cortex-M0+; store 1736/1664 B and CcuRuntime 16224/15544 B respectively.
These are RAM sizes, not raw media formats. Commissioned binding lookup and
replacement scan at most 36 zones; no heap was added. CCU links at 321,620 B text
/ 291,964 B BSS, +2,168/+1,328 B from the previous moisture increment, with 44%
configured RAM headroom. All four image gates pass; target stack high-water,
full-tick latency, real durable media and commissioned timing remain unqualified.

GP-08 timing-policy increment (2026-11-05): `irr_moisture_t` is 80 B on host and
Cortex-M0+ (compiler probes), with one conservative aggregate bucket and no heap.
Loop scans remain bounded by 36 entries. Pending tracking is an additional
bounded scan; a recurrence gate uses the scheduler predicate's maximum 47 day
slots for the uint16-minute window domain. Target full-tick latency is not yet
measured. CCU links at 319,452 B text (+600 B) / 290,636 B BSS (unchanged), passing
the configured RAM/flash gates. Durable policy encoding/storage and commissioned
sample age/response limits remain unqualified; these RAM structs are not a
persisted media format.

GP-12 component sizing (2026-11-05): the new RAM-only `irr_budget_t` uses 824 B
per context, measured by host and Cortex-M0+ compiler object-size probes. It has
16 shared reservation/debit slots and no heap. Each API scans a fixed maximum
of 16 slots; elapsed target execution time is not yet measured. CCU compiles
the module but does not allocate or call a production context, so linker
garbage collection leaves the image footprint unchanged. PC runtime integration,
durable encoded records, campaign state and stack headroom remain unqualified;
the struct size is not a storage-format size or evidence that GP-12 is complete.

Initial software storage budgets, pending physical-layout assignment against
CP-01/CP-16. Eight start slots is a declared product-capacity bound, not an
irrigation safety value. Every encoder must define exact offsets/lengths and
reject overflow.

| Record | Max encoded size |
| --- | ---: |
| Zone record (incl. envelope) | 256 B |
| Explicit start slots per zone | 8 |
| Essential operation record | 256 B |
| Redundant region manifest | 512 B |
| WC zone bank (36 zones x 256 B) | 9,216 B + bank metadata |
| Two generations of the zone bank | >= 18,432 B |

`IRR_RECORD_MAX_PAYLOAD` (used by VC) is **not** enlarged to fit WC records;
larger WC configuration/operation records use dedicated bounded encoders whose
encoded sizes are derived from field budgets, not a nominal 128-byte struct.
GP-09/GP-10 must produce an exact region ledger for both generations (journal,
checkpoint, live debit, update staging, history). If actual media cannot fit the
approved profile, the software limits are revised explicitly at the capacity
gate rather than shrinking a safety record.
