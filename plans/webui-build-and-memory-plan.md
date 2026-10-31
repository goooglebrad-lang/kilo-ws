# WebUI Build Options, Firmware Size Gating and Memory Minimization Plan

Status: **implemented (S25 §2, minify pipeline + gzip serving; S39 acceptance test); remaining: §3 memory work**.
§1 (WebUI compact vs plain profiles) and §2 (firmware size reporting and fit
gate) are implemented; the acceptance test and documentation reconciliation
landed in S39. §3 (memory minimization) is still open and is tracked as
Tasks 2/3/6 in `plans/remaining-implementation-plan.md`. This document
supplements `plans/BUILD.md` and `docs/memory-partitions.md`.

---

## 0. Current-state facts (verified)

- The Web UIs (`webui/`, `testui/`) have **no build step**: they are plain
  vanilla HTML/CSS/JS served verbatim from the repo by `apps/wc_server.c`
  (prefix `webui/`) and `apps/sim_server.cpp` (prefix `testui/`), resolved at
  runtime relative to the process CWD.
- **No Node/npm/npx** is installed; **Python 3.13** is present but has no
  minifier libraries (`htmlmin`, `cssmin`, `rjsmin` all missing).
- WebUI payload today: `webui/` ≈ 55 KiB (index 2.8 KiB, CSS 6.3 KiB, ~20 JS
  files ≈ 44 KiB); `testui/` ≈ 5 KiB.
- Firmware sizes (fresh cross build, `arm-none-eabi-gcc` 14.2.1):

  | Target | text | data | bss | Flash | RAM (8 KiB) |
  | --- | --- | --- | --- | --- | --- |
  | pc | 11808 | 4 | 4508 | 11812 B / 46 KiB (25.7%) | 4512 B (55.1%) |
  | vc | 9036 | 4 | 4636 | 9040 B / 14 KiB (64.6%) | 4640 B (56.6%) |
  | wc_psu | 7468 | 4 | 4528 | 7472 B / 14 KiB (53.4%) | 4532 B (55.3%) |
  | wc_ccu | 8164 | 0 | 704 | 8164 B / 4 MiB (~0%) | 704 B (placeholder) |

- RAM is dominated by the FreeRTOS heap: `configTOTAL_HEAP_SIZE = 4096` in
  `hal/mcu/freertos/FreeRTOSConfig.h`, injected per-target in
  `firmware/CMakeLists.txt:29`; the 4096 B reserve sits in `.bss`.
- `firmware/CMakeLists.txt` already links with `-Wl,--print-memory-usage`,
  `-fdata-sections -ffunction-sections` + `--gc-sections`, emits
  `size --format=berkeley` and produces `.map/.hex/.bin`. The linker already
  **hard-fails** if a section overflows a `MEMORY` region. There is no explicit
  headroom gate and no machine-readable size report.
- `docs/memory-partitions.md` holds the S02 skeleton numbers (5364 B flash),
  which are now **stale** relative to the current build.

---

## 1. WebUI build options: compact (default) vs plain (debug) — DONE

### 1.1 Goal

Two selectable profiles for the static assets:

- **A) Max compacting (default for `Release`/`MinSizeRel`)** — minified
  HTML/CSS/JS plus optional pre-compressed (gzip) variants served with
  `Content-Encoding: gzip`.
- **B) Plain files (default for `Debug`)** — the current verbatim files, for
  debuggability.

### 1.2 Design

- New CMake option `IRR_WEBUI_MINIFY` (default derived from
  `CMAKE_BUILD_TYPE`: ON unless `Debug`).
- A `webui` build step produces a dist tree under
  `${CMAKE_BINARY_DIR}/webui_dist/` and `testui_dist/`, mirroring the source
  layout, so `index.html` still references `style.css`, `js/*.js` with the same
  relative paths and the ordered classic `<script>` order is preserved (no
  bundling — it must stay `file://`-safe and non-module).
- Server path selection: replace the hard-coded `"webui"`/`"testui"` prefixes
  in `apps/wc_server.c` / `apps/sim_server.cpp` with a compile-time define
  (e.g. `IRR_WEBUI_DIR`, `IRR_TESTUI_DIR`) that points at the source tree in
  debug and the dist tree in compact mode.

### 1.3 Minifier toolchain

- **Preferred (full minify + gzip): Node** — `html-minifier-terser`,
  `clean-css`, `terser`. Node is already the documented prerequisite for the
  Playwright UI tests (currently absent), so this reuses the same gate.
- **Fallback (works today, no Node): a small self-contained Python minifier**
  (`tools/minify.py`): strip comments and collapse whitespace for HTML/CSS; for
  JS, do a conservative pass (strip `/* */` and safe `//` comments, collapse
  blank lines/trailing whitespace) with **no identifier renaming**. A naive JS
  minifier is unsafe around `//` in URL strings and regex literals, so renaming
  is explicitly out of scope for the Python path.
- **Compression**: `gzip -9` each dist asset to `<file>.gz`; the static
  handlers check for `<file>.gz` + `Accept-Encoding: gzip` and respond with
  `Content-Encoding: gzip`, else serve the uncompressed file. (This is also the
  shape the CCU can later serve from flash/SD.)

### 1.4 Acceptance

- `Debug` build: `/` serves the verbatim source files (byte-identical).
- `Release`/`MinSizeRel` build: `/` serves the minified (and, when gzip is
  enabled, smaller) assets; `Content-Type`/`Content-Length` correct; the UI
  still loads and works in a browser.
- A CTest case (`integration/test_webui_serve.c` or similar) asserts the dist
  tree exists and is served when the option is on.

---

## 2. RAM/FLASH size reporting and fit gate on every build — DONE

### 2.1 Goal

Every firmware build reports `.text/.rodata/.data/.bss` and per-region
Flash/RAM usage, and **fails** when a binary does not fit — including a
soft headroom reserve, not just the linker's hard overflow.

### 2.2 Design

- Keep the existing `-Wl,--print-memory-usage` and `size --format=berkeley`
  (human-readable) output.
- Add a per-target POST_BUILD check `cmake/size_check.cmake` (invoked with
  `cmake -P`), run automatically on every firmware build:
  1. Run `arm-none-eabi-size -A` and parse section sizes.
  2. Read the region limits from the linker script (`FLASH`, `RAM`).
  3. Write a machine-readable report `build/target/firmware/<name>.size.json`.
  4. **Fail** with a clear message when:
     - RAM headroom < 20% (the plan §4.4 engineering gate), or
     - Flash headroom < the configured reserve (e.g. 2 KiB config reserve +
       defined growth margin).
- Option `IRR_FIRMWARE_SIZE_GATE` (default ON) to disable the soft gate for
  exploratory builds; the linker hard-overflow error always remains.
- "Every build" visibility from the host build: the host build cannot build
  firmware today (`CMakeLists.txt` skips `firmware/` unless
  `CMAKE_CROSSCOMPILING`). Add an optional `IRR_BUILD_FIRMWARE` option (or a
  `firmware-size` target) that configures the firmware targets in the host
  build **when the Arm toolchain is found** (`cmake/toolchains/arm-none-eabi.cmake`
  already searches `~/.local/arm-none-eabi-toolchain/usr/bin` then `/usr/bin`).
  When the toolchain is absent, the target is skipped with a warning, never a
  hard error.
- Refresh `docs/memory-partitions.md` automatically (or via the same report)
  so the published table stops drifting from the build.

### 2.3 Acceptance

- A deliberately oversized fixture (e.g. a large static array) makes the build
  fail with the headroom message, not just a linker error.
- A passing build prints a one-line summary per target:
  `pc: flash 11812/47104 (25.7%)  ram 4512/8192 (55.1%)  headroom OK`.

---

## 3. Memory minimization — analysis and plan (no implementation yet)

### 3.1 Where the memory goes

- **RAM (most constrained, 8 KiB):** ~4.5 KiB used, of which the FreeRTOS
  heap reserve (`configTOTAL_HEAP_SIZE = 4096`) is ~4 KiB. Static application
  allocations are only a few hundred bytes. So the heap is the single largest
  lever.
- **Flash:** VC is the tightest (64.6% of 14 KiB), then PSU (53.4%), PC
  (25.7%). CCU is effectively empty (placeholder).

### 3.2 Minimization plan (ordered by impact)

1. **Replace the FreeRTOS heap with static allocation.** Set
   `configTOTAL_HEAP_SIZE` to 0 (or the measured minimum) and convert any
   `pvPortMalloc` to statically sized queues/objects. This is already mandated
   by plan §4.4 ("final design moves to static allocation"). Expected: frees
   ~4 KiB RAM — the highest-impact change.
2. **Right-size the communication buffers.** Adopt the plan §4.4 illustrative
   budget (VC: 512 B RX ring, 288 B TX, 143 B decoded frame, one cached
   response) and measure actual worst-case instead of over-allocating. Reduce
   per-target task stacks using stack high-water marks.
3. **Flash: enable LTO.** Add `-flto` to firmware targets (keeping
   `-ffunction-sections -fdata-sections --gc-sections` and `-Os` from
   MinSizeRel). Measure per-target win; watch for debug/ABI tradeoffs and keep
   it off in `Debug`.
4. **Prevent libc bloat.** Verify with `nm`/the map file that no `printf`/
   `sprintf` floating-point formatting or `__aeabi_d*` soft-float helpers are
   pulled into small MCUs (plan §4.1.1 already forbids printf float formatting
   and C++ containers/heap in small-MCU code).
5. **Move non-critical work to the CCU.** History aggregation, log presentation
   and configuration authoring already belong on the CCU (plan §4.4); keep PC/
   VC/PSU images to safety/control/communication only.
6. **Share code, avoid duplication** across the C11 core (single codec,
   storage, scheduler implementation compiled once).
7. **Trim features only by explicit decision.** If a required behavior cannot
   fit, report a requirements conflict rather than silently dropping it
   (plan §4.4). Deferrals must be recorded in `docs/blocked-features.md`.

### 3.3 Triggers and re-measurement

- Run the minimization work when: (a) any target trips the new 20% RAM-headroom
  gate, (b) VC/PSU flash exceeds ~80% (they are the tight ones), or (c) a new
  increment lands that adds a measured, unexpected jump in either region.
- Re-measure after every increment using the §2 size-report and update
  `docs/memory-partitions.md` so the table always matches the last build.

### 3.4 Explicitly out of scope for now

- Actual implementation of any §3 change (this document is analysis only).
- Hardware-level optimizations (linker placement in specific banks, XIP
  tuning, PSRAM) — those belong to hardware bring-up, not this milestone.

---

## 4. Suggested order of execution

1. §2 (size report + fit gate) — smallest, highest safety value, unblocks §3
   measurement.
2. §1 (WebUI build options) — independent of firmware; unblocks compacting.
3. §3.2 items 1–2 (heap → static, buffer right-sizing) — the real RAM wins.
4. §3.2 item 3 (LTO) and 4 (libc audit) — flash wins.
5. Refresh `docs/memory-partitions.md` and `plans/BUILD.md` to document the new
   options, target, and gate.
