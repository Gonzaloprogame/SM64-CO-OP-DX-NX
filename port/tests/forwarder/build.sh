#!/usr/bin/env bash
# Builds port/tests/forwarder/chaintest.nro (see chaintest.c) with the project's build image.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
OUT="${ROOT}/build/forwarder-test"
mkdir -p "${OUT}"
docker run --rm -v "${ROOT}:/work" -w /work "${DEVKITPRO_IMAGE:-sm64coopdx-nx-build}" bash -c '
set -e
B=/opt/devkitpro; export PATH=$B/devkitA64/bin:$B/tools/bin:$PATH
O=/work/build/forwarder-test
aarch64-none-elf-gcc -O2 -Wall -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE -D__SWITCH__ \
  -I$B/libnx/include -specs=$B/libnx/switch.specs -L$B/libnx/lib \
  -o $O/chaintest.elf /work/port/tests/forwarder/chaintest.c -lnx
nacptool --create chaintest test 1 $O/chaintest.nacp >/dev/null
elf2nro $O/chaintest.elf $O/chaintest.nro --nacp=$O/chaintest.nacp >/dev/null
chown -R '"$(id -u):$(id -g)"' $O'
echo "[forwarder-test] ${OUT}/chaintest.nro"
