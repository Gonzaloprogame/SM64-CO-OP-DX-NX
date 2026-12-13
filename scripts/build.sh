#!/usr/bin/env bash
# Builds the sm64coopdx Nintendo Switch port.
#
#   scripts/build.sh            dependencies + game .nro + installer .nro + SD-card package
#   scripts/build.sh game       game only          (deps must exist)
#   scripts/build.sh installer  installer only (builds the HOME menu forwarder first)
#   scripts/build.sh forwarder  HOME menu forwarder only (port/forwarder)
#   scripts/build.sh deps       third-party libraries only
#   scripts/build.sh package    SD-card zip from existing build outputs
#   scripts/build.sh clean      remove every build output
#
# Runs inside the official devkitpro/devkita64 Docker image when it is not already
# inside a devkitPro environment. Extra make arguments: MAKEFLAGS_EXTRA="DEBUG=1".
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
IMAGE="${DEVKITPRO_IMAGE:-sm64coopdx-nx-build}"
JOBS="${JOBS:-$(nproc)}"
TARGET="${1:-all}"

# Re-run inside the container unless devkitPro is already available. The checkout belongs to
# the host user and the container runs as root: tell git inside it to trust the checkout
# (otherwise it refuses to read upstream/ with "dubious ownership").
if [ -z "${DEVKITPRO:-}" ] || [ ! -d "${DEVKITPRO}/libnx" ]; then
    command -v docker >/dev/null || { echo "error: neither devkitPro nor docker is available" >&2; exit 1; }
    if ! docker image inspect "${IMAGE}" >/dev/null 2>&1; then
        echo "[build] creating build image ${IMAGE} (docker/Dockerfile)"
        docker build -t "${IMAGE}" "${ROOT}/docker"
    fi
    exec docker run --rm -e JOBS="${JOBS}" -e MAKEFLAGS_EXTRA="${MAKEFLAGS_EXTRA:-}" \
        -e HOST_UID="$(id -u)" -e HOST_GID="$(id -g)" \
        -e GIT_CONFIG_COUNT=1 -e GIT_CONFIG_KEY_0=safe.directory -e GIT_CONFIG_VALUE_0='*' \
        -v "${ROOT}:/work" -w /work "${IMAGE}" bash scripts/build.sh "${TARGET}"
fi

export PATH="${DEVKITPRO}/devkitA64/bin:${DEVKITPRO}/tools/bin:${PATH}"
command -v hexdump >/dev/null || { echo "error: hexdump is required (Debian: apt install bsdextrautils)" >&2; exit 1; }
OUT="${ROOT}/build"
VERSION="$(sed -n 's/^#define SM64COOPDX_VERSION "v\(.*\)"/\1/p' "${ROOT}/upstream/src/pc/network/version.h")"
PORT_VERSION="$(cat "${ROOT}/port/VERSION")"

prepare_tree() {
    # Apply the port (overlay files + patches) on a clean copy of the pinned upstream.
    "${ROOT}/scripts/prepare_tree.sh" "${OUT}/src"
}

build_deps() {
    bash "${ROOT}/deps/build_deps.sh"
}

build_game() {
    prepare_tree
    # Port version for the game's log and crash reports; rewritten only when it changes so
    # make rebuilds what includes it.
    local vh="${OUT}/src/src/pc/switch/switch_version.h"
    local vline="#define SWITCH_PORT_VERSION \"${PORT_VERSION}\""
    [ "$(cat "${vh}" 2>/dev/null)" = "${vline}" ] || echo "${vline}" > "${vh}"
    [ -f "${OUT}/deps/lib/liblua53.a" ] || build_deps
    make -C "${OUT}/src" TARGET_SWITCH=1 SWITCH_DEPS="${OUT}/deps" \
        SWITCH_ICON="${ROOT}/port/assets/icon.jpg" -j"${JOBS}" ${MAKEFLAGS_EXTRA:-}
    mkdir -p "${OUT}/game"
    cp "${OUT}/src/build/us_pc/sm64coopdx.nro" "${OUT}/game/"
    echo "[build] game: ${OUT}/game/sm64coopdx.nro"
}

build_forwarder() {
    # Program of the HOME menu icon that the installer creates (based on nx-hbloader).
    make -C "${ROOT}/port/forwarder" -j"${JOBS}"
    echo "[build] forwarder: ${ROOT}/port/forwarder/forwarder.nso, forwarder.npdm"
}

build_installer() {
    build_forwarder
    # The installer carries the game: stage the game files and their manifest into its RomFS.
    "${ROOT}/scripts/stage_payload.sh" "${OUT}/src/build/us_pc" "${OUT}/installer-romfs" "${VERSION}" "${PORT_VERSION}"
    # Files for the HOME menu icon, which the installer builds on the console.
    mkdir -p "${OUT}/installer-romfs/forwarder"
    cp "${ROOT}/port/forwarder/forwarder.nso" "${ROOT}/port/forwarder/forwarder.npdm" "${OUT}/installer-romfs/forwarder/"
    cp "${ROOT}/port/assets/icon.jpg" "${OUT}/installer-romfs/forwarder/icon.jpg"
    rm -f "${ROOT}/installer/sm64coopdx-installer.nro" # RomFS changes are not tracked by make
    # Neither are version changes (compiled into the code and the NACP): rebuild on a change.
    local stamp="${ROOT}/installer/build/.versions"
    if [ "$(cat "${stamp}" 2>/dev/null)" != "${VERSION} ${PORT_VERSION}" ]; then
        rm -rf "${ROOT}/installer/build" "${ROOT}/installer/sm64coopdx-installer.elf" \
               "${ROOT}/installer/sm64coopdx-installer.nacp"
    fi
    mkdir -p "${ROOT}/installer/build"
    echo "${VERSION} ${PORT_VERSION}" > "${stamp}"
    make -C "${ROOT}/installer" -j"${JOBS}" GAME_VERSION="${VERSION}" PORT_VERSION="${PORT_VERSION}" \
        ROMFS="${OUT}/installer-romfs"
    mkdir -p "${OUT}/installer"
    cp "${ROOT}/installer/sm64coopdx-installer.nro" "${OUT}/installer/"
    echo "[build] installer: ${OUT}/installer/sm64coopdx-installer.nro"
}

package() {
    "${ROOT}/scripts/package.sh" "${VERSION}" "${PORT_VERSION}"
}

fix_owner() {
    # Files created in the container belong to root; give them back to the host user.
    if [ -n "${HOST_UID:-}" ]; then
        chown -R "${HOST_UID}:${HOST_GID}" "${OUT}" "${ROOT}/installer" "${ROOT}/port/forwarder" 2>/dev/null || true
    fi
}
trap fix_owner EXIT

case "${TARGET}" in
    all)       build_deps; build_game; build_installer; package ;;
    deps)      build_deps ;;
    game)      build_game ;;
    installer) build_installer ;;
    forwarder) build_forwarder ;;
    package)   package ;;
    clean)     rm -rf "${OUT}"; make -C "${ROOT}/installer" clean; make -C "${ROOT}/port/forwarder" clean ;;
    *)         echo "unknown target: ${TARGET}" >&2; exit 2 ;;
esac
