#!/usr/bin/env bash
# Builds crashtest.nro (crash report check, see crashtest.c) into build/crash-test/.
#   bash port/tests/crash/build.sh
# Then: python3 scripts/symbolize.py <crashtest.txt> build/crash-test/crashtest.elf
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
IMAGE="${DEVKITPRO_IMAGE:-sm64coopdx-nx-build}"

if [ -z "${DEVKITPRO:-}" ] || [ ! -d "${DEVKITPRO}/libnx" ]; then
    exec docker run --rm -v "${ROOT}:/work" -w /work "${IMAGE}" bash port/tests/crash/build.sh
fi

OUT="${ROOT}/build/crash-test"
mkdir -p "${OUT}"
# Same optimisation level as the game (-O2), so frame records are kept the same way.
"${DEVKITPRO}/devkitA64/bin/aarch64-none-elf-gcc" \
    -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE -O2 -g -std=gnu11 -Wall \
    -D__SWITCH__ -DTARGET_SWITCH=1 -isystem "${DEVKITPRO}/libnx/include" \
    "${ROOT}/port/tests/crash/crashtest.c" "${ROOT}/port/overlay/src/pc/switch/switch_crash.c" \
    -specs="${DEVKITPRO}/libnx/switch.specs" -L"${DEVKITPRO}/libnx/lib" -lnx -o "${OUT}/crashtest.elf"
"${DEVKITPRO}/tools/bin/nacptool" --create crashtest "sm64coopdx-nx tests" "1.0" "${OUT}/crashtest.nacp" >/dev/null
"${DEVKITPRO}/tools/bin/elf2nro" "${OUT}/crashtest.elf" "${OUT}/crashtest.nro" --nacp="${OUT}/crashtest.nacp" >/dev/null
echo "[crash-test] ${OUT}/crashtest.nro"
