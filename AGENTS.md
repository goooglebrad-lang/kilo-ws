# Project Instructions

## English correction rule (always active)

The user communicates in English and makes frequent spelling, grammar, and wording errors. For every request:

1. **Correct first.** Rewrite the user's request in correct English.
2. **Rephrase awkward wording** — fix clunky or unnatural phrasing, not just spelling/grammar.
3. **Show the correction.** Reply with a short block:
   ```
   Corrected: "<corrected request>"
   Fixes: <brief list of what changed>
   ```
4. **Then implement** exactly what the corrected request means.
5. **Never refuse or stall** because of writing mistakes — correct, then act.
6. **Keep it concise.** Corrections are short; do not lecture or over-explain.
7. **English only.** Flag only English issues; ignore other languages unless asked.

Correction level: corrected sentence + brief fix list. Strictness: spelling, grammar, and rephrasing awkward wording.

## Local Playwright acceptance tooling (verified 2026-12-07)

Playwright is not in `webui/node_modules`, but a working installation exists outside the repo:

- Module root: `/home/dmitry/.local/share/kilo-playwright/node_modules`
- CLI: `/home/dmitry/.local/share/kilo-playwright/node_modules/@playwright/test/cli.js`
- Version: `1.65.2`
- Browsers: `/home/dmitry/.cache/ms-playwright` (matching Chromium: `chromium-1255` and `chromium_headless_shell-1255`, browser `159.0.8154.6`)
- Required system libraries: Chromium does **not** launch without `LD_LIBRARY_PATH=/home/dmitry/.local/pw-deps/usr/lib/x86_64-linux-gnu` (provides `libnspr4.so`, `libnss3.so`, and related dependencies).

Run browser specs from `webui/` with:

```bash
LD_LIBRARY_PATH=/home/dmitry/.local/pw-deps/usr/lib/x86_64-linux-gnu \
NODE_PATH=/home/dmitry/.local/share/kilo-playwright/node_modules \
node /home/dmitry/.local/share/kilo-playwright/node_modules/@playwright/test/cli.js test
```

A minimal launch plus test-runner smoke check passed with those two environment variables. The repo's acceptance specs still require their configured simulator/server binary (see `webui/playwright.config.js`), so a passing smoke launch does not by itself prove acceptance. Never install packages into the working tree or download browsers to run these specs; use the paths above.

The host server serves the staged minified tree (`<build>/webui/webui_dist`), not the source tree. After changing `webui/`, rebuild the staged assets before browser acceptance:

```bash
cmake --build /tmp/kilo/moisture-cap-build --target webui_dist -j 4
```

Verified working invocation against the current isolated build:

```bash
cd webui
LD_LIBRARY_PATH=/home/dmitry/.local/pw-deps/usr/lib/x86_64-linux-gnu \
NODE_PATH=/home/dmitry/.local/share/kilo-playwright/node_modules \
WEBUI_SERVER_BINARY=/tmp/kilo/moisture-cap-build/bin/sim_wc_server \
node /home/dmitry/.local/share/kilo-playwright/node_modules/@playwright/test/cli.js \
  test acceptance.spec.js --reporter=line
```

`acceptance.spec.js` passed 12/12 with this setup (2026-12-07).
