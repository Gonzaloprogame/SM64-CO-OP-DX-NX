#!/usr/bin/env bash
# PC side of coopnettest.nro: builds the CoopNet server and example client from deps/coopnet
# (host g++, libcurl dev files), starts the server on port 34197 and a client that creates an
# "sm64coopdx2" lobby, and keeps sending "hello-from-pc" to the lobby's peers.
#   bash port/tests/net/coopnet_peer.sh [seconds]       (default 150)
# Pass when the client log shows "Received from <id>: hello from switch".
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
OUT="${ROOT}/build/net-test/coopnet-host"
SECS="${1:-150}"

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
    while [ ${SECONDS} -lt ${end} ]; do sleep 2; echo "send hello-from-pc" >&3; done
) &
FEEDER=$!
timeout "${SECS}" "${OUT}/src/bin/client" create <cmd.fifo >client.log 2>&1 || true
kill ${FEEDER} ${SERVER} 2>/dev/null || true
wait 2>/dev/null || true
echo "[coopnet-peer] server log: ${OUT}/server.log"
echo "[coopnet-peer] client log: ${OUT}/client.log"
if grep -q "Received from .*: hello from switch" client.log; then
    echo "[coopnet-peer] PASS: the PC client received data from the Switch"
else
    echo "[coopnet-peer] FAIL: nothing received from the Switch"; exit 1
fi
