# LAN Listen Plan — Reach WC/SIM Servers From Another Device

**Status: implemented (2026-11-07).** Server default remains loopback; `start.sh`
defaults `BIND=0.0.0.0` for LAN access.

## Goal

Let the merged `sim_wc_server` (WC product UI + API on `WC_PORT`, simulator UI +
API on `SIM_PORT`) be reachable from another notebook on the same network, not
only from `127.0.0.1`. This enables the intended phone/tablet/remote-device
workflow: a second machine opens `http://<host-lan-ip>:8080/` and `8081/`.

## Current state

- `hal/host/socket.c:22` hardcodes `htonl(INADDR_LOOPBACK)`, so `irr_socket_listen()`
  binds every listener to `127.0.0.1` only (`hal/host/socket.h:23` documents it).
- `apps/sim_wc_server.cpp:111-112` calls `irr_socket_listen()` for both ports and
  prints `http://127.0.0.1:…` (`:117-119`); there is no bind-address option.
- `start.sh` passes only `--wc-port`/`--sim-port` and prints `127.0.0.1` URLs.
- The product UI already uses a relative API base (`webui/js/api.js:4`,
  `const API = "/api/v1"`), so once the server binds a LAN address the browser
  calls the host it was loaded from — no frontend change is required.
- The HTTP layer already enforces same-origin mutation protection
  (`shared/net/http.c:337-350` `mutation_origin_allowed`, plus `Sec-Fetch-Site` /
  `Origin`/`Host` checks). Binding a LAN address therefore does **not** reopen
  wildcard CORS. Full trusted-Host/rebinding + session-token policy remains
  GP-26 work and is out of scope here.

## Changes

### 1. Socket adapter — configurable bind address (`hal/host/socket.{h,c}`)

- Add a bind-address-aware listener while keeping the existing API backward
  compatible (7 test call sites depend on `irr_socket_listen`):

  ```c
  /* Listen on bind_addr:port ("127.0.0.1", "0.0.0.0", or a specific IPv4).
   * Returns a listening fd (>=0) or IRR_SOCKET_ERR. */
  int irr_socket_listen_addr(uint16_t port, const char *bind_addr);
  ```

- Implement `irr_socket_listen_addr()` by parsing `bind_addr` with
  `inet_pton(AF_INET, bind_addr, &addr.sin_addr)` and reusing the existing
  socket/bind/listen body; return `IRR_SOCKET_ERR` on an unparseable address.
- Keep `irr_socket_listen(port)` as a thin wrapper over
  `irr_socket_listen_addr(port, "127.0.0.1")` so tests keep loopback semantics.
- `irr_socket_connect()` stays loopback: it is only the test client, and
  connecting to `127.0.0.1` still reaches a `0.0.0.0` listener on the same host.

### 2. Server CLI (`apps/sim_wc_server.cpp`)

- Add `--bind <addr>` (default `127.0.0.1`), parsed alongside the existing
  `--wc-port`/`--sim-port` flags.
- Replace the two `irr_socket_listen(...)` calls with
  `irr_socket_listen_addr(wc_port, bind_addr)` / `irr_socket_listen_addr(sim_port, bind_addr)`.
- Update the startup banner: print the bind address, and when it is `0.0.0.0`
  add a hint that the service is reachable on every interface (use the host's
  LAN IP from the client).

### 3. Launcher script (`start.sh`)

- Add `BIND="${BIND:-0.0.0.0}"` and pass `--bind "$BIND"`.
- Print both the localhost URLs and the LAN URLs using the host's primary IP,
  e.g. `LAN_IP="$(hostname -I 2>/dev/null | awk '{print $1}')"`, falling back to
  a placeholder when no IP is available.
- `BIND=127.0.0.1 ./start.sh` restores the local-only behavior.

### 4. Security posture (no code change beyond the above)

- The binary default stays loopback; LAN exposure is explicit via `--bind`
  (following `audit.md` F16 "make LAN listening explicit and opt-in").
- `start.sh` opts into `0.0.0.0` for the requested convenience, but this is
  clearly documented as local containment, not authentication. Note in README
  that trusted-Host/session-token hardening is still pending (GP-26).

## Verification

- Build: `cmake --build build/host --parallel`.
- Regression: `ctest --test-dir build/host --output-on-failure --no-tests=error`
  (integration tests continue to use loopback via `irr_socket_listen`).
- Manual LAN reach:
  - Start with `./start.sh` (or `./build/host/bin/sim_wc_server --bind 0.0.0.0`).
  - From a second device: `curl http://<host-lan-ip>:8080/api/v1/status` and
    open `http://<host-lan-ip>:8080/` / `http://<host-lan-ip>:8081/`.
- Negative: with `--bind 127.0.0.1` a remote client is refused; an invalid
  address (`--bind not-an-ip`) fails fast with a clear error.

## Documentation to update

- `README.md` — replace the "Listeners remain loopback-only" statement with the
  bind-address behavior; add a "Connecting from another device (LAN)" note under
  §2/§3 with the `--bind`/`BIND` usage and the security caveat.
- `docs/GUIDE.md` — add this plan to the table of contents.
- `docs/FILE-INDEX.md` — add this plan entry; update the `hal/host/socket.h/.c` and
  `apps/sim_wc_server.cpp` one-liners to mention the bind-address parameter.
