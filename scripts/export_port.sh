#!/usr/bin/env bash
# Developer tool: captures the changes made inside the upstream/ submodule working tree
# into the port's layout, so the submodule can stay at the pinned upstream commit.
#   modified upstream files -> port/patches/sm64coopdx/<path>.patch (one per file)
#   new files               -> port/overlay/<path>
# Workflow: scripts/prepare_tree.sh upstream-dev ... edit ... or edit upstream/ directly,
# then run this script and commit port/.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
UP="${ROOT}/upstream"
PATCHES="${ROOT}/port/patches/sm64coopdx"
OVERLAY="${ROOT}/port/overlay"

rm -rf "${PATCHES}" "${OVERLAY}"
mkdir -p "${PATCHES}" "${OVERLAY}"

git -C "${UP}" diff --name-only | while read -r f; do
    name="$(echo "$f" | tr '/' '_').patch"
    git -C "${UP}" diff -- "$f" > "${PATCHES}/${name}"
done

git -C "${UP}" ls-files --others --exclude-standard | while read -r f; do
    mkdir -p "${OVERLAY}/$(dirname "$f")"
    cp "${UP}/$f" "${OVERLAY}/$f"
done

echo "patches: $(ls "${PATCHES}" | wc -l)  overlay files: $(find "${OVERLAY}" -type f | wc -l)"
