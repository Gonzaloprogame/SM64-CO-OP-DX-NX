#!/usr/bin/env bash
# PC side of coopnettest.nro: builds the CoopNet server and example client from deps/coopnet
# (host g++, libcurl dev files), starts the server on port 34197 and a client that, in "create"
# mode, creates an "sm64coopdx2" lobby, or in "join" mode keeps looking for one (the Switch
# hosting: coopnettest_server.txt "... host") and joins it; it keeps sending "hello-from-pc"
# to the lobby's peers.
#   bash port/tests/net/coopnet_peer.sh [seconds] [create|join]   (default 150 create)
# Pass when the client log shows "Received from <id>: hello from switch".
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
OUT="${ROOT}/build/net-test/coopnet-host"
SECS="${1:-150}"
MODE="${2:-create}"

if [ ! -x "${OUT}/src/bin/server" ] || [ ! -x "${OUT}/src/bin/client" ]; then
    rm -rf "${OUT}"; mkdir -p "${OUT}"
    cp -a "${ROOT}/deps/coopnet" "${OUT}/src"
    rm -rf "${OUT}/src/.git"
    make -C "${OUT}/src" -j"$(nproc)" LOGGING=1 server client >"${OUT}/build.log" 2>&1
fi

cd "${OUT}"
rm -f cmd.fifo; mkfifo cmd.fifo
"${OUT}/src/bin/server" >server.log 2>&1 &
SERVER=$!
sleep 1
# The example client connects to localhost:34197 and runs its argument as the first command.
(
    exec 3>cmd.fifo
    end=$((SECONDS + SECS))
    while [ ${SECONDS} -lt ${end} ]; do
        sleep 2
        last="$(grep -E "Peer (begin|end)" client.log 2>/dev/null | tail -1 || true)"
        if [ "${MODE}" = join ] && { [ -z "${last}" ] || [[ "${last}" == *"Peer end"* ]]; }; then
            # list, then join the last lobby listed, until a peer appears (again after the
            # Switch host leaves and hosts a new lobby)
            echo "list" >&3; sleep 1; echo "join" >&3
        else
            echo "send hello-from-pc" >&3
        fi
    done
) &
FEEDER=$!
FIRST=create; [ "${MODE}" = join ] && FIRST=list
timeout "${SECS}" "${OUT}/src/bin/client" ${FIRST} <cmd.fifo >client.log 2>&1 || true
kill ${FEEDER} ${SERVER} 2>/dev/null || true
wait 2>/dev/null || true
echo "[coopnet-peer] server log: ${OUT}/server.log"
echo "[coopnet-peer] client log: ${OUT}/client.log"
if grep -q "Received from .*: hello from switch" client.log; then
    echo "[coopnet-peer] PASS: the PC client received data from the Switch"
else
    echo "[coopnet-peer] FAIL: nothing received from the Switch"; exit 1
fi
