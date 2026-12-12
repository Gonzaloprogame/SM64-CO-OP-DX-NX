#!/usr/bin/env bash
# Builds egltest.nro (window/EGL configuration check, see egltest.c) into build/gfx-test/.
#   bash port/tests/gfx/build.sh
# Run it on the console from the Homebrew Menu; the report is written to sdmc:/egltest.txt.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
IMAGE="${DEVKITPRO_IMAGE:-sm64coopdx-nx-build}"

if [ -z "${DEVKITPRO:-}" ] || [ ! -d "${DEVKITPRO}/libnx" ]; then
    exec docker run --rm -v "${ROOT}:/work" -w /work "${IMAGE}" bash port/tests/gfx/build.sh
fi

OUT="${ROOT}/build/gfx-test"
mkdir -p "${OUT}"
PL="${DEVKITPRO}/portlibs/switch"
"${DEVKITPRO}/devkitA64/bin/aarch64-none-elf-gcc" \
    -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE -O1 -g -std=gnu11 -Wall \
    -D__SWITCH__ -isystem "${DEVKITPRO}/libnx/include" -I"${PL}/include" \
    "${ROOT}/port/tests/gfx/egltest.c" \
    -specs="${DEVKITPRO}/libnx/switch.specs" -L"${PL}/lib" -L"${DEVKITPRO}/libnx/lib" \
    -lSDL2 -lEGL -lGLESv2 -lglapi -ldrm_nouveau -lstdc++ -lnx -lm -lpthread -o "${OUT}/egltest.elf"
"${DEVKITPRO}/tools/bin/nacptool" --create egltest "sm64coopdx-nx tests" "1.0" "${OUT}/egltest.nacp" >/dev/null
"${DEVKITPRO}/tools/bin/elf2nro" "${OUT}/egltest.elf" "${OUT}/egltest.nro" --nacp="${OUT}/egltest.nacp" >/dev/null
echo "[gfx-test] ${OUT}/egltest.nro"
