#!/usr/bin/env bash
# Builds nettest.nro: the game's direct-connection network module (src/pc/network/socket,
# as patched for the Switch, from the prepared tree build/src) driven by nettest.c.
#   bash port/tests/net/build.sh            -> build/net-test/nettest.nro
#   bash port/tests/net/build.sh upstream   -> build/net-test/nettest-upstream.nro
#                                              (same test, unpatched upstream socket files)
# Run on the console (or an emulator) with port/tests/net/peer.py on the PC, see docs/TESTING.md.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
IMAGE="${DEVKITPRO_IMAGE:-sm64coopdx-nx-build}"
VARIANT="${1:-patched}"

if [ -z "${DEVKITPRO:-}" ] || [ ! -d "${DEVKITPRO}/libnx" ]; then
    exec docker run --rm -v "${ROOT}:/work" -w /work "${IMAGE}" bash port/tests/net/build.sh "${VARIANT}"
fi

TREE="${ROOT}/build/src"
[ -f "${TREE}/src/pc/network/socket/socket.c" ] || { echo "error: run scripts/prepare_tree.sh build/src first" >&2; exit 1; }
OUT="${ROOT}/build/net-test"
mkdir -p "${OUT}"

if [ "${VARIANT}" = upstream ]; then
    SRC="${ROOT}/upstream/src/pc/network/socket"
    NAME=nettest-upstream
else
    SRC="${TREE}/src/pc/network/socket"
    NAME=nettest
fi

CC="${DEVKITPRO}/devkitA64/bin/aarch64-none-elf-gcc"
ARCH="-march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE"
"${CC}" ${ARCH} -O1 -g -std=gnu11 -w \
    -D__SWITCH__ -DTARGET_SWITCH=1 -D_LANGUAGE_C -DNON_MATCHING=1 -DAVOID_UB=1 -DF3DEX_GBI_2E=1 \
    -isystem "${DEVKITPRO}/libnx/include" -I"${DEVKITPRO}/portlibs/switch/include" \
    -I"${TREE}" -I"${TREE}/include" -I"${TREE}/src" -I"${ROOT}/deps/lua" \
    "${ROOT}/port/tests/net/nettest.c" "${ROOT}/port/tests/net/nx_glue.c" "${SRC}/socket.c" "${SRC}/socket_linux.c" \
    -specs="${DEVKITPRO}/libnx/switch.specs" -L"${DEVKITPRO}/libnx/lib" -lnx \
    -o "${OUT}/${NAME}.elf"
"${DEVKITPRO}/tools/bin/nacptool" --create "${NAME}" "sm64coopdx-nx tests" "1.0" "${OUT}/${NAME}.nacp" >/dev/null
"${DEVKITPRO}/tools/bin/elf2nro" "${OUT}/${NAME}.elf" "${OUT}/${NAME}.nro" --nacp="${OUT}/${NAME}.nacp" >/dev/null
echo "[net-test] ${OUT}/${NAME}.nro"
