#!/usr/bin/env bash
# Creates a buildable source tree: the pinned upstream commit + port/overlay + port/patches.
#   scripts/prepare_tree.sh <destination>
# Existing build outputs in <destination>/build are kept so rebuilds are incremental.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DEST="${1:?usage: prepare_tree.sh <destination>}"
STAMP="${DEST}/.port-stamp"

[ -e "${ROOT}/upstream/.git" ] || { echo "error: upstream/ is empty: run 'git submodule update --init'" >&2; exit 1; }

# Fingerprint of upstream commit + port sources: skip the work when nothing changed.
fingerprint="$(git -C "${ROOT}/upstream" rev-parse HEAD; \
    find "${ROOT}/port/overlay" "${ROOT}/port/patches" -type f -print0 | sort -z | xargs -0 sha1sum)"
fingerprint="$(echo "${fingerprint}" | sha1sum | cut -d' ' -f1)"
if [ -f "${STAMP}" ] && [ "$(cat "${STAMP}")" = "${fingerprint}" ]; then
    echo "[tree] ${DEST} is up to date"
    exit 0
fi

mkdir -p "${DEST}"
# Remove everything but previous build outputs, then extract pristine upstream sources.
find "${DEST}" -mindepth 1 -maxdepth 1 ! -name build -exec rm -rf {} +
git -C "${ROOT}/upstream" archive --format=tar HEAD | tar -x -C "${DEST}"

cp -a "${ROOT}/port/overlay/." "${DEST}/"
for p in "${ROOT}"/port/patches/sm64coopdx/*.patch; do
    [ -e "$p" ] || continue
    patch -d "${DEST}" -p1 --quiet --forward < "$p" || { echo "error: patch failed: $p" >&2; exit 1; }
done

echo "${fingerprint}" > "${STAMP}"
echo "[tree] prepared ${DEST} (upstream $(git -C "${ROOT}/upstream" rev-parse --short HEAD) + port)"
