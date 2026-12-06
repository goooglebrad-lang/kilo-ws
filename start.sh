#!/usr/bin/env bash
# Start the merged Web UI backend and open the two pages in a browser.
#   sim_wc_server -> http://127.0.0.1:8080/  (product WC UI)
#                    http://127.0.0.1:8081/  (simulator UI)
# Local only by default. LAN requires ALLOW_LAN=1; wildcard binding additionally
# requires comma-separated TRUSTED_HOSTS. These checks are not authentication.
# SCENARIO_JOBS=1 opts in to isolated registered fixture execution.
set -uo pipefail

cd "$(dirname "$0")"

BIN_DIR="build/host/bin"
BIN="$BIN_DIR/sim_wc_server"
RUN_DIR=".run"
WC_PORT="${WC_PORT:-8080}"
SIM_PORT="${SIM_PORT:-8081}"
BIND="${BIND:-127.0.0.1}"
NAME="sim_wc_server"

#BIND="${BIND:-0.0.0.0}"
#ALLOW_LAN="${ALLOW_LAN:-1}"

if [ "$#" -gt 1 ] || { [ "$#" -eq 1 ] && [ "$1" != "--dry-run" ]; }; then
    echo "usage: $0 [--dry-run] (BIND, ALLOW_LAN=0|1, TRUSTED_HOSTS=name,ip, SCENARIO_JOBS=0|1)" >&2
    exit 1
fi
for port in "$WC_PORT" "$SIM_PORT"; do
    if [[ ! "$port" =~ ^[1-9][0-9]{0,4}$ ]] || (( port > 65535 )); then
        echo "error: launcher ports must be canonical integers from 1 to 65535" >&2
        exit 1
    fi
done
if [ "${ALLOW_LAN:-0}" != "0" ] && [ "${ALLOW_LAN:-0}" != "1" ]; then
    echo "error: ALLOW_LAN must be 0 or 1" >&2
    exit 1
fi
if [ "${SCENARIO_JOBS:-0}" != "0" ] && [ "${SCENARIO_JOBS:-0}" != "1" ]; then
    echo "error: SCENARIO_JOBS must be 0 or 1" >&2
    exit 1
fi
ACCESS_ARGS=(--bind "$BIND")
if [ "${ALLOW_LAN:-0}" = "1" ]; then ACCESS_ARGS+=(--allow-lan); fi
if [[ "$BIND" != 127.* ]] && [ "${ALLOW_LAN:-0}" != "1" ]; then
    echo "error: non-loopback BIND requires ALLOW_LAN=1" >&2
    exit 1
fi
TRUSTED=()
if [ -n "${TRUSTED_HOSTS:-}" ]; then
    if [[ "$TRUSTED_HOSTS" = ,* || "$TRUSTED_HOSTS" = *, || "$TRUSTED_HOSTS" = *,,* ]]; then
        echo "error: TRUSTED_HOSTS contains an empty name" >&2
        exit 1
    fi
    IFS=, read -r -a TRUSTED <<< "$TRUSTED_HOSTS"
    for host in "${TRUSTED[@]}"; do ACCESS_ARGS+=(--trusted-host "$host"); done
fi
if [ "$BIND" = "0.0.0.0" ] && [ "${#TRUSTED[@]}" -eq 0 ]; then
    echo "error: wildcard BIND requires explicit TRUSTED_HOSTS" >&2
    exit 1
fi
COMMAND=("$BIN" --wc-port "$WC_PORT" --sim-port "$SIM_PORT" "${ACCESS_ARGS[@]}"
    --persist "$RUN_DIR/wc_state.json")
if [ "${SCENARIO_JOBS:-0}" = "1" ]; then COMMAND+=(--scenario-jobs); fi
if [ "${1:-}" = "--dry-run" ]; then
    printf '%q ' "${COMMAND[@]}"
    printf '\n'
    exit 0
fi

if [ ! -x "$BIN" ]; then
    echo "error: server binary not found under $BIN_DIR" >&2
    echo "build it first with: ./rebuild.sh" >&2
    exit 1
fi

mkdir -p "$RUN_DIR"
"${COMMAND[@]}" \
    > "$RUN_DIR/$NAME.log" 2>&1 &
echo $! > "$RUN_DIR/$NAME.pid"
sleep 0.4
if ! kill -0 "$(cat "$RUN_DIR/$NAME.pid")" 2>/dev/null; then
    echo "error: $NAME failed to start (ports $WC_PORT/$SIM_PORT in use?). See $RUN_DIR/$NAME.log" >&2
    exit 1
fi
echo "started $NAME (pid $(cat "$RUN_DIR/$NAME.pid")) on ports $WC_PORT (WC) and $SIM_PORT (sim)"

URL_HOST="$BIND"
if [ "$URL_HOST" = "0.0.0.0" ]; then URL_HOST="127.0.0.1"; fi
WC_URL="http://$URL_HOST:$WC_PORT/"
SIM_URL="http://$URL_HOST:$SIM_PORT/"

echo
echo "WC product UI:  $WC_URL"
echo "Simulator UI:   $SIM_URL"

if [ "${ALLOW_LAN:-0}" = "1" ]; then
    echo "LAN access opted in: no authentication or TLS; keep this off public networks."
    for host in "${TRUSTED[@]}"; do
        printf 'Trusted WC URL: http://%s:%s/\n' "$host" "$WC_PORT"
        printf 'Trusted simulator URL: http://%s:%s/\n' "$host" "$SIM_PORT"
    done
fi

open_browser() {
    if command -v xdg-open >/dev/null 2>&1; then
        xdg-open "$1" >/dev/null 2>&1 &
    elif command -v open >/dev/null 2>&1; then
        open "$1" >/dev/null 2>&1 &
    else
        echo "(no xdg-open/open found; open the links above manually)" >&2
    fi
}

# open_browser "$WC_URL"
# open_browser "$SIM_URL"
