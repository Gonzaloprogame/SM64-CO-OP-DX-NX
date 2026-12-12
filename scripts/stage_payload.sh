#!/usr/bin/env bash
# Copies the built game into the installer's RomFS and writes the payload manifest
# ("<sha1> <size> <path>" per file), which the installer uses to install and verify.
#   scripts/stage_payload.sh <game build dir> <romfs dir> <game version> <port version>
set -euo pipefail
SRC="${1:?game build dir}"; ROMFS="${2:?romfs dir}"; GAME_VERSION="${3:?}"; PORT_VERSION="${4:?}"
FILES="${ROMFS}/payload/files"

[ -f "${SRC}/sm64coopdx.nro" ] || { echo "error: ${SRC}/sm64coopdx.nro not found: build the game first" >&2; exit 1; }

rm -rf "${ROMFS}"
mkdir -p "${FILES}"
cp "${SRC}/sm64coopdx.nro" "${FILES}/"
# Read-only game data that the desktop builds also ship next to the executable.
for d in lang mods palettes dynos; do
    [ -d "${SRC}/${d}" ] && cp -r "${SRC}/${d}" "${FILES}/"
done
# Never ship stray build or OS files.
find "${FILES}" \( -name '*.o' -o -name '*.d' -o -name '.DS_Store' -o -name 'Thumbs.db' \) -delete

MANIFEST="${ROMFS}/payload/manifest.txt"
{
    echo "# sm64coopdx Switch port payload"
    echo "# game=${GAME_VERSION}"
    echo "# port=${PORT_VERSION}"
    (cd "${FILES}" && find . -type f | sed 's|^\./||' | LC_ALL=C sort | while IFS= read -r f; do
        printf '%s %s %s\n' "$(sha1sum "$f" | cut -d' ' -f1)" "$(stat -c %s "$f")" "$f"
    done)
} > "${MANIFEST}"

count=$(grep -vc '^#' "${MANIFEST}")
size=$(du -sh "${FILES}" | cut -f1)
echo "[payload] ${count} files, ${size} -> ${ROMFS}/payload"

# UI font for the installer itself (outside payload/: it is not installed on the SD).
mkdir -p "${ROMFS}/font"
cp "$(dirname "$0")/../installer/assets/font/DejaVuSans.ttf" "${ROMFS}/font/"
