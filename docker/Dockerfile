# Build environment for the sm64coopdx Switch port: the official devkitPro AArch64
# image plus the host tools the sm64coopdx Makefile expects.
# Pinned to the image the port was tested with (libnx 4.12.0, switch-mesa 20.1.0,
# switch-sdl2 2.28.5), so local and GitHub Actions builds use the same toolchain.
FROM devkitpro/devkita64@sha256:1fc388c3a0d34bd2045a6dadcb1020e069d5f876a187fd705de14b4440c00282

# hexdump (bsdextrautils) converts the sound banks into C arrays during the build.
RUN apt-get update \
 && apt-get install -y --no-install-recommends bsdextrautils \
 && rm -rf /var/lib/apt/lists/*
