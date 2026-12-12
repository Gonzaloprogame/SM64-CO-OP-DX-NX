# Build environment for the sm64coopdx Switch port: the official devkitPro AArch64
# image plus the host tools the sm64coopdx Makefile expects.
FROM devkitpro/devkita64:latest

# hexdump (bsdextrautils) converts the sound banks into C arrays during the build.
RUN apt-get update \
 && apt-get install -y --no-install-recommends bsdextrautils \
 && rm -rf /var/lib/apt/lists/*
