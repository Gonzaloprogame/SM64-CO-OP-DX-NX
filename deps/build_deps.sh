#!/usr/bin/env bash
# Builds the third-party libraries that sm64coopdx ships only as PC binaries
# (Lua 5.3, libjuice, libcoopnet) for Nintendo Switch (aarch64, libnx).
# Must run inside the devkitpro/devkita64 container (see scripts/build.sh).
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT="${ROOT}/build/deps"
WORK="${ROOT}/build/deps-work"
JOBS="${JOBS:-$(nproc)}"

: "${DEVKITPRO:?DEVKITPRO is not set: run this inside the devkitpro/devkita64 container}"
# shellcheck disable=SC1091
source "${DEVKITPRO}/switchvars.sh"
CC=aarch64-none-elf-gcc
CXX=aarch64-none-elf-g++
AR=aarch64-none-elf-gcc-ar

mkdir -p "${OUT}/lib" "${OUT}/include" "${WORK}"

# ---------------------------------------------------------------- Lua 5.3.5
# No LUA_USE_POSIX/DLOPEN: io.popen and C modules are unavailable on Switch and
# Lua reports them as unsupported instead of failing to link.
build_lua() {
    local src="${ROOT}/deps/lua" obj="${WORK}/lua"
    mkdir -p "${obj}"
    local objs=()
    for f in "${src}"/*.c; do
        case "$(basename "$f")" in lua.c|luac.c|onelua.c|ltests.c) continue ;; esac
        local o="${obj}/$(basename "${f%.c}").o"
        ${CC} ${CFLAGS} ${CPPFLAGS} -std=gnu99 -DLUA_COMPAT_5_2 -c "$f" -o "$o"
        objs+=("$o")
    done
    rm -f "${OUT}/lib/liblua53.a"
    ${AR} rcs "${OUT}/lib/liblua53.a" "${objs[@]}"
    echo "[deps] liblua53.a OK"
}

# ---------------------------------------------------------------- libjuice 1.6.2
build_juice() {
    local b="${WORK}/libjuice"
    rm -rf "$b"
    rm -rf "${WORK}/libjuice-src"
    # Patch a throw-away copy so the submodule stays pristine.
    cp -a "${ROOT}/deps/libjuice" "${WORK}/libjuice-src"
    rm -rf "${WORK}/libjuice-src/.git"
    for p in "${ROOT}"/deps/patches/libjuice/*.patch; do
        [ -e "$p" ] || continue
        patch -d "${WORK}/libjuice-src" -p1 --forward < "$p"
    done
    aarch64-none-elf-cmake -S "${WORK}/libjuice-src" -B "$b" \
        -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF \
        -DNO_SERVER=ON -DNO_TESTS=ON -DNO_EXPORT_HEADER=ON >/dev/null
    cmake --build "$b" -j"${JOBS}" --target juice-static
    cp "$b/libjuice-static.a" "${OUT}/lib/libjuice.a"
    mkdir -p "${OUT}/include/juice"
    cp "${WORK}/libjuice-src/include/juice/juice.h" "${OUT}/include/juice/"
    rm -rf "${WORK}/libjuice-src"
    echo "[deps] libjuice.a OK"
}

# ---------------------------------------------------------------- libcoopnet
build_coopnet() {
    local copy="${WORK}/coopnet-src" src="${WORK}/coopnet-src/common" obj="${WORK}/coopnet"
    rm -rf "${copy}" "${obj}"
    cp -a "${ROOT}/deps/coopnet" "${copy}"
    rm -rf "${copy}/.git"
    for p in "${ROOT}"/deps/patches/coopnet/*.patch; do
        [ -e "$p" ] || continue
        patch -d "${copy}" -p1 --forward < "$p"
    done
    mkdir -p "${obj}"
    local objs=()
    for f in "${src}"/*.cpp; do
        local o="${obj}/$(basename "${f%.cpp}").o"
        ${CXX} ${CXXFLAGS} ${CPPFLAGS} -std=gnu++17 -DJUICE_STATIC \
            -I"${src}" -I"${OUT}/include" -c "$f" -o "$o"
        objs+=("$o")
    done
    rm -f "${OUT}/lib/libcoopnet.a"
    ${AR} rcs "${OUT}/lib/libcoopnet.a" "${objs[@]}"
    cp "${src}/libcoopnet.h" "${OUT}/include/"
    echo "[deps] libcoopnet.a OK"
}

build_lua
build_juice
build_coopnet
echo "[deps] all dependencies built into ${OUT}"
