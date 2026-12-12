#!/usr/bin/env bash
# Builds libctest.nro and libctest_nowrap.nro (NULL-path wrappers, see libctest.c) into
# build/libc-test/.
#   bash port/tests/libc/build.sh
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
IMAGE="${DEVKITPRO_IMAGE:-sm64coopdx-nx-build}"

if [ -z "${DEVKITPRO:-}" ] || [ ! -d "${DEVKITPRO}/libnx" ]; then
    exec docker run --rm -v "${ROOT}:/work" -w /work "${IMAGE}" bash port/tests/libc/build.sh
fi

OUT="${ROOT}/build/libc-test"
mkdir -p "${OUT}"
CC="${DEVKITPRO}/devkitA64/bin/aarch64-none-elf-gcc"
CFLAGS=(-march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE -O2 -g -std=gnu11 -Wall
        -D__SWITCH__ -DTARGET_SWITCH=1 -isystem "${DEVKITPRO}/libnx/include")
LDFLAGS=(-specs="${DEVKITPRO}/libnx/switch.specs" -L"${DEVKITPRO}/libnx/lib" -lnx)

# The same list as SWITCH_LIBC_WRAP in port/patches/sm64coopdx/Makefile.patch.
WRAP=$(sed -n 's/^+ *SWITCH_LIBC_WRAP := //p' "${ROOT}/port/patches/sm64coopdx/Makefile.patch")
[ -n "${WRAP}" ] || { echo "SWITCH_LIBC_WRAP not found in Makefile.patch" >&2; exit 1; }
WRAPFLAGS=()
for f in ${WRAP}; do WRAPFLAGS+=("-Wl,--wrap=${f}"); done

"${CC}" "${CFLAGS[@]}" "${ROOT}/port/tests/libc/libctest.c" \
    "${ROOT}/port/overlay/src/pc/switch/switch_libc_compat.c" \
    "${WRAPFLAGS[@]}" "${LDFLAGS[@]}" -o "${OUT}/libctest.elf"
"${CC}" "${CFLAGS[@]}" -DNO_WRAP "${ROOT}/port/tests/libc/libctest.c" \
    "${LDFLAGS[@]}" -o "${OUT}/libctest_nowrap.elf"

for t in libctest libctest_nowrap; do
    "${DEVKITPRO}/tools/bin/nacptool" --create "${t}" "sm64coopdx-nx tests" "1.0" "${OUT}/${t}.nacp" >/dev/null
    "${DEVKITPRO}/tools/bin/elf2nro" "${OUT}/${t}.elf" "${OUT}/${t}.nro" --nacp="${OUT}/${t}.nacp" >/dev/null
    echo "[libc-test] ${OUT}/${t}.nro"
done
