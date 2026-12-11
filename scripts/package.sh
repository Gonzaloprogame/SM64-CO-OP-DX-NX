#!/usr/bin/env bash
# Builds the distributable archives in build/dist:
#   sm64coopdx-switch-<game>-port<port>.zip         installer .nro + documentation (recommended)
#   sm64coopdx-switch-<game>-port<port>-manual.zip  the game folder ready to copy to the SD card
# Neither archive contains any ROM or original game data.
#   scripts/package.sh <game version> <port version>
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
GAME_VERSION="${1:?}"; PORT_VERSION="${2:?}"
OUT="${ROOT}/build"
DIST="${OUT}/dist"
NAME="sm64coopdx-switch-${GAME_VERSION}-port${PORT_VERSION}"
INSTALLER="${OUT}/installer/sm64coopdx-installer.nro"
PAYLOAD="${OUT}/installer-romfs/payload/files"

[ -f "${INSTALLER}" ] || { echo "error: build the installer first" >&2; exit 1; }
[ -d "${PAYLOAD}" ] || { echo "error: payload not staged" >&2; exit 1; }
command -v zip >/dev/null || { echo "error: zip is required" >&2; exit 1; }

rm -rf "${DIST}"
mkdir -p "${DIST}/stage-installer/switch/sm64coopdx-installer" "${DIST}/stage-manual/switch/sm64coopdx/user"

# Recommended: just the installer, which carries the game inside.
cp "${INSTALLER}" "${DIST}/stage-installer/switch/sm64coopdx-installer/"
# The installer embeds DejaVu Sans as its UI font; its license travels with it.
cp "${ROOT}/installer/assets/font/LICENSE-DejaVu.txt" "${DIST}/stage-installer/switch/sm64coopdx-installer/"
for doc in INSTALL TROUBLESHOOTING; do
    cp "${ROOT}/docs/${doc}.md" "${DIST}/stage-installer/${doc}.txt"
    cp "${ROOT}/docs/${doc}.md" "${DIST}/stage-manual/${doc}.txt"
done

# Manual: the game folder itself; the user puts the ROM into switch/sm64coopdx/user/.
cp -r "${PAYLOAD}/." "${DIST}/stage-manual/switch/sm64coopdx/"
echo "Copy your Super Mario 64 (USA) .z64 ROM into this folder." > "${DIST}/stage-manual/switch/sm64coopdx/user/PUT-YOUR-ROM-HERE.txt"

(cd "${DIST}/stage-installer" && zip -qr -X "${DIST}/${NAME}.zip" .)
(cd "${DIST}/stage-manual" && zip -qr -X "${DIST}/${NAME}-manual.zip" .)
rm -rf "${DIST}/stage-installer" "${DIST}/stage-manual"
(cd "${DIST}" && sha256sum ./*.zip > SHA256SUMS.txt)
ls -la "${DIST}"
