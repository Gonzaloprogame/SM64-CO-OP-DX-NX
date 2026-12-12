#!/usr/bin/env bash
# Builds modaudiotest.nro (mod audio on the Switch, see modaudiotest.c) into build/audio-test/
# and the test sounds into build/audio-test/sd/ (copy modaudiotest/ to the root of the SD).
# Uses the game's miniaudio from the prepared source tree (scripts/prepare_tree.sh build/src,
# which scripts/build.sh game runs).
#   bash port/tests/audio/build.sh
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
IMAGE="${DEVKITPRO_IMAGE:-sm64coopdx-nx-build}"
SRC="${ROOT}/build/src/src"
[ -f "${SRC}/pc/utils/miniaudio.c" ] || { echo "missing ${SRC}: run scripts/prepare_tree.sh build/src" >&2; exit 1; }

if [ -z "${DEVKITPRO:-}" ] || [ ! -d "${DEVKITPRO}/libnx" ]; then
    [ -f "${ROOT}/build/audio-test/sd/modaudiotest/stream_440.ogg" ] || bash "${ROOT}/port/tests/audio/gen_files.sh"
    exec docker run --rm -v "${ROOT}:/work" -w /work "${IMAGE}" bash port/tests/audio/build.sh
fi

OUT="${ROOT}/build/audio-test"
mkdir -p "${OUT}/obj"
PL="${DEVKITPRO}/portlibs/switch"
CC="${DEVKITPRO}/devkitA64/bin/aarch64-none-elf-gcc"
# Same target and optimisation as the game.
CFLAGS=(-march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE -O2 -g -std=gnu11
        -D__SWITCH__ -DTARGET_SWITCH=1 -isystem "${DEVKITPRO}/libnx/include" -I"${PL}/include" -I"${SRC}")
# The game's third-party audio code, unchanged (no warnings: not ours).
"${CC}" "${CFLAGS[@]}" -w -c "${SRC}/pc/utils/miniaudio.c" -o "${OUT}/obj/miniaudio.o"
"${CC}" "${CFLAGS[@]}" -w -c "${SRC}/pc/utils/stb_vorbis.c" -o "${OUT}/obj/stb_vorbis.o"
"${CC}" "${CFLAGS[@]}" -Wall -c "${ROOT}/port/overlay/src/pc/switch/switch_mod_audio.c" -o "${OUT}/obj/switch_mod_audio.o"
"${CC}" "${CFLAGS[@]}" -Wall -I"${ROOT}/port/overlay/src/pc/switch" -c "${ROOT}/port/tests/audio/modaudiotest.c" -o "${OUT}/obj/modaudiotest.o"
"${CC}" -specs="${DEVKITPRO}/libnx/switch.specs" -march=armv8-a+crc+crypto -mtp=soft -fPIE \
    "${OUT}/obj/modaudiotest.o" "${OUT}/obj/switch_mod_audio.o" "${OUT}/obj/miniaudio.o" "${OUT}/obj/stb_vorbis.o" \
    -L"${PL}/lib" -L"${DEVKITPRO}/libnx/lib" \
    -lSDL2 -lEGL -lGLESv2 -lglapi -ldrm_nouveau -lstdc++ -lnx -lm -lpthread -o "${OUT}/modaudiotest.elf"
"${DEVKITPRO}/tools/bin/nacptool" --create modaudiotest "sm64coopdx-nx tests" "1.0" "${OUT}/modaudiotest.nacp" >/dev/null
"${DEVKITPRO}/tools/bin/elf2nro" "${OUT}/modaudiotest.elf" "${OUT}/modaudiotest.nro" --nacp="${OUT}/modaudiotest.nacp" >/dev/null
echo "[audio-test] ${OUT}/modaudiotest.nro (sounds: ${OUT}/sd/modaudiotest/)"
