# Firmware size gate: incremental rebuild + verifiable freshness

Status: implemented 2026-11-08 (see `docs/implementing.md`, "Firmware Size Gate
Freshness").

## Goal

Make `./rebuild.sh` (sim preset) guarantee, on every run:

1. Any cross-compiled MCU target whose inputs changed is rebuilt (`pc`, `vc`,
   `wc_psu`, `wc_ccu`).
2. The RAM/FLASH size gate re-runs for every rebuilt ELF and rewrites its
   report.
3. The summary shows sizes recomputed from the *current* ELFs and fails loudly
   if any report is missing, stale, or inconsistent — never a silent "OK" from
   old files.
4. A warm, unchanged run stays fast: no full Pico SDK rebuild, no forced clean.

Non-goal: delete `build/target` on every sim build (costly and unnecessary when
the incremental path is trustworthy).

## Current state (verified 2026-11-08)

- `firmware` is an `ALL` custom target that always runs nested configure+build
  of `build/target` (`CMakeLists.txt:62-78`).
- Incremental detection already works: touching `controllers/pc/pc_node.c` made
  the nested build relink only `pc` and rerun `size_check[pc]`; the other three
  targets were untouched.
- Gaps:
  | # | Gap | Effect |
  |---|-----|--------|
  | 1 | `size_summary.cmake` trusts `*.size.json` and globs whatever exists (`cmake/size_summary.cmake:23-70`) | an old-but-present report prints `OK` |
  | 2 | Missing ARM toolchain only `message(WARNING ...)` (`CMakeLists.txt:91-93`) | gate silently skipped |
  | 3 | No expected-target list | adding a target without a gate, or a deleted report, goes unnoticed |
  | 4 | Rebuild detection is mtime-only (Make) | clock skew / restored files can skip a rebuild while the summary still passes |
  | 5 | `size-summary` is separate from `ALL` and has no dependency on `firmware` | running it alone can read stale reports |
  | 6 | Gate is not checked by `ctest` | a `ctest`-only workflow never validates it |
  | 7 | No cold option in `rebuild.sh` | no escape hatch when mtime-based detection is suspected |

## Decisions

1. **Keep the nested build incremental on unchanged inputs.** A run whose input
   hash equals the last successful build and whose ELFs/reports are intact is a
   no-op: no configure, no build. When the hash or an artifact is not current,
   the nested build is configured once and forced clean (`--clean-first`),
   because Make's mtime detection can miss a changed-but-older file. This keeps
   the no-change path fast and makes the changed path correct.
2. **Content-hash the gate inputs on every build.** `cmake/firmware_build.cmake`
   computes SHA256 over the target input set before touching `build/target` and
   compares it with the last successful build. The target configure computes the
   same hash with the same function and writes it to the gate manifest; the
   report embeds that hash. This catches mtime-skipped rebuilds that a
   timestamp check cannot (source mtime older than object).
3. **Recompute sizes from the ELFs in the summary** with `arm-none-eabi-size`
   and compare against the JSON values. JSON becomes a cache, not an authority.
4. **Fail closed**: `IRR_BUILD_TARGET=ON` + no ARM compiler ⇒ configure error,
   not a warning. Users who really want a host-only build pass
   `-DIRR_BUILD_TARGET=OFF`.
5. **Manifest-driven expectations**: the firmware configure writes the expected
   target list, limits, size tool, and input hash, so the summary does not guess
   from a glob.
6. **Validate in `ctest` too**, so `cmake --build` + `ctest` is sufficient
   without `rebuild.sh`.
7. **One hash computation per run**: the script computes the hash before the
   configure, and the configure recomputes the same value for the manifest; a
   mismatch is a hard error. The summary reads the manifest; it never re-hashes.
8. **The summary must not build**: `size-summary` does not depend on `firmware`.
   It verifies and fails on stale data instead of silently triggering a second
   target build (which made `./rebuild.sh` run the firmware target twice).

## Phase 1 — Fail-closed toolchain and manifest (small)

Files: `CMakeLists.txt`, `firmware/CMakeLists.txt`, new
`cmake/firmware_inputs.cmake`, new output `build/target/firmware/gate-manifest.cmake`.

- In `CMakeLists.txt` (`:62-95`):
  - Replace the `else()` warning with `message(FATAL_ERROR ...)` telling the
    user to install `arm-none-eabi-gcc` or pass `-DIRR_BUILD_TARGET=OFF`.
  - Keep the toolchain search hint list as is.
  - Do **not** make `size-summary` depend on `firmware`: the summary verifies
    and fails on pre-run reports, but must not cause a second target build in
    `./rebuild.sh`.
  - Pass `-DJSON_DIR=...` to the summary; drop the hardcoded default path from
    `cmake/size_summary.cmake`.
- In `firmware/CMakeLists.txt`, after the four targets are declared:
  - `include(cmake/firmware_inputs.cmake)`; call
    `irr_firmware_input_hash(IRR_GATE_INPUT_HASH)`.
  - Write `gate-manifest.cmake` next to the reports containing:
    ```cmake
    set(IRR_GATE_INPUT_HASH "<sha256>")
    set(IRR_GATE_SIZE "<arm-none-eabi-size path>")
    set(IRR_GATE_TARGETS pc vc wc_psu wc_ccu)
    set(IRR_GATE_ELF_DIR "<build>/bin")
    set(IRR_GATE_FLASH_LEN_<t> ...)   # optional; limits already in the JSON
    ```
    It is rewritten on every nested configure (which the sim target always
    triggers).
- Forward `-DINPUT_HASH=${IRR_GATE_INPUT_HASH}` to both gate invocations
  (`firmware/CMakeLists.txt:79-85` and `:234-245`).

## Phase 2 — Input hash and clean-on-change

Files: new `cmake/firmware_inputs.cmake`, new `cmake/firmware_build.cmake`.

- Sorted `file(SHA256)` over project inputs that affect target images:
  `controllers/{pc,vc,wc/psu,wc/ccu}/**`, `shared/{comm,control,data}/**`,
  `shared/CMakeLists.txt`, `hal/mcu/**`, `hal/include/**`, `firmware/**`,
  `cmake/toolchains/**`, `cmake/deps_target.cmake`, `CMakeLists.txt`,
  `CMakePresets.json`, plus the vendored `third_party/freertos-kernel/**` and
  `third_party/stm32g0/**`.
- Append toolchain identity: compiler path, compiler version (obtained by
  running `-dumpfullversion` in both the script and the target configure),
  `CMAKE_BUILD_TYPE`, `PICO_BOARD`.
- Exclude `third_party/pico-sdk/**` by default (thousands of files); add an
  option `IRR_GATE_HASH_PICO_SDK` (default OFF) if the configure cost is
  acceptable. Document that pico-sdk-only edits still rebuild via Make mtime but
  are not hash-verified.
- Re-glob on every invocation (no `CONFIGURE_DEPENDS`): the script runs before
  each build, so added/removed files change the hash and trigger a configure.
- `cmake/firmware_build.cmake` owns the whole nested target lifecycle:
  1. Computes the hash before touching `build/target`.
  2. Skips configure and build when the hash equals `last-build.hash` and every
     expected ELF/report exists with the same hash.
  3. Otherwise configures once, verifies the manifest hash equals the script
     hash (hard error on mismatch), and builds with `--clean-first`.
  4. Writes `last-build.hash` only after success.
  A stale object cannot survive an edit regardless of file timestamps, and an
  unchanged run does no target work at all.

## Phase 3 — Report and summary become self-verifying

Files: `cmake/size_check.cmake`, `cmake/size_summary.cmake`.

- `size_check.cmake`:
  - Accept `INPUT_HASH`; add `"input_hash"` and `"elf"` (absolute path) to the
    JSON. Keep `ok`/limits.
- `size_summary.cmake`:
  - Require and include `gate-manifest.cmake`; error if it is missing.
  - For each expected target from `IRR_GATE_TARGETS`:
    1. ELF exists; report exists.
    2. `report.input_hash == manifest hash` else `STALE REPORT` (remedy text:
       `rm -rf build/target` or `./rebuild.sh --cold`).
    3. `report.mtime >= elf.mtime` else `STALE REPORT`.
    4. Re-run `arm-none-eabi-size --format=berkeley <elf>`; recompute
       text/data/bss, flash/RAM used, percentages, and headroom; compare with
       the JSON values. Any mismatch ⇒ `FAIL`.
    5. Re-apply the same rules as `size_check.cmake` (overflow, RAM headroom
       < 20 %, flash reserve) so a tampered/old "ok": true cannot pass.
  - FAIL if a report exists for a target not in the manifest, or an expected
    report is missing.
  - Print the recomputed numbers (the ones the user sees are always actual) and
    a final `gate: verified N/N targets (hash <prefix>)` line.
- Consider moving the shared "measure + rules" logic into
  `cmake/size_common.cmake` so `size_check.cmake` and `size_summary.cmake` do
  not drift.

## Phase 4 — rebuild.sh UX and ctest

Files: `rebuild.sh`, `tests/CMakeLists.txt`, docs.

- `rebuild.sh`:
  - Keep `sim` incremental. Add `--cold` (e.g. `./rebuild.sh sim --cold` or
    `IRR_TARGET_CLEAN=1 ./rebuild.sh`) that removes `build/target` before
    configuring, for suspected mtime anomalies.
  - Keep the existing order: build (gate runs in-build) → `ctest` → summary.
  - Invoke `cmake -P cmake/size_summary.cmake` directly for the summary instead
    of `--target size-summary`: the build target would make the host build
    system check (and, in this clock-skewed environment, reconfigure the host)
    just to print a report.
  - The summary is the assertion; no log scraping needed.
- `tests/CMakeLists.txt`:
  - When the target gate is enabled, add a `gate`-labeled CTest
    `firmware_size_reports` that runs `cmake -P cmake/size_summary.cmake` with
    the manifest dir. It only reads ELFs/reports, so it stays fast and runs
    after the build phase.
  - This makes `cmake --build --preset sim && ctest` a complete validation path.
- Docs: update `docs/BUILD.md` (gate semantics, `--cold`, why JSON is cached
  but verified), `README.md:218-226`, `docs/ARCHITECTURE.md:120`,
  `docs/FILE-INDEX.md` (new `firmware_inputs.cmake`), and add an entry to
  `docs/implementing.md` describing the change and the verification run.

## Verification matrix (run after implementation)

| Step | Command | Expected |
|---|---|---|
| Warm no-op | `./rebuild.sh` twice | 2nd run: one `firmware` target invocation, `up to date; skipping configure/build`, 0 target configures, summary `verified 4/4`, exit 0 |
| Summary alone | `cmake --build build/host --target size-summary` | prints the verified summary; no firmware target/configure/build |
| One MCU source | edit `controllers/pc/pc_node.c` (content) and build | hash changed ⇒ configure + clean rebuild; 4 relinks/gates; summary matches |
| Shared source | edit `shared/comm/codec.c` and build | hash changed ⇒ clean rebuild of all four targets |
| Linker template | edit `hal/mcu/stm32g0/stm32g0.ld.in` and build | clean rebuild, all STM32 targets relink and re-gate |
| Stale report | restore an old `pc.size.json` / bogus `input_hash` | next build detects it and rebuilds clean; summary-only exits 1 with `STALE` |
| Deleted report | `rm build/target/firmware/vc.size.json` | next build detects it and rebuilds clean; summary-only exits 1 with `missing report` |
| Real overflow | temporarily lower `RAM_LEN` for one target | sim build fails at POST_BUILD with `SIZE GATE FAILED` |
| Missing toolchain | `PATH=... ./rebuild.sh` without ARM gcc | configure fails (no silent success) |
| Clock-skew simulation | set a source mtime older than its object, change its bytes | hash change forces clean rebuild; reports and summary match the new sources |
| ctest-only path | `cmake --build --preset sim && ctest` | `firmware_size_reports` passes; stale case fails |

## Risks / open points

- Hash scope is a policy choice: excluding `third_party/pico-sdk` leaves a small
  verification hole; including it adds configure time. Measure before deciding.
- Any change to a hashed input (including a comment in a shared target file)
  forces a full target rebuild. That is the cost of correctness; the no-change
  path skips the target tree entirely. Narrowing the hash is possible if it
  becomes painful.
- The manifest and reports must be written atomically enough that a failed
  configure does not leave a mismatched pair; the nested configure exits
  non-zero and the outer build stops, so this is acceptable.
- Nested `cmake --build --parallel` does not share the outer jobserver; keep the
  current `--parallel` or add a bounded `--parallel 2` if oversubscription
  shows up.
- Gate input hash changes when only host-only files under `shared/` change;
  that is intentional (shared files are linked into firmware). Keep host-only
  trees (`sim/`, `apps/`, `webui/`, `tests/`) out of the hash.
