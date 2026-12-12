#!/usr/bin/env bash
# Makes the test sounds for modaudiotest (see modaudiotest.c) with ffmpeg, into
# build/audio-test/sd/modaudiotest/. Copy that folder to the root of the SD card.
#   bash port/tests/audio/gen_files.sh
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
OUT="${ROOT}/build/audio-test/sd/modaudiotest"
mkdir -p "${OUT}"
command -v ffmpeg >/dev/null || { echo "ffmpeg is needed" >&2; exit 1; }
FF=(ffmpeg -hide_banner -loglevel error -y)
# Sines at exactly half scale (0.5), every channel generated directly (no up-mixing, which
# would lower the level by 3 dB). RMS of each: 0.5 / sqrt(2) of full scale = 11585.
# 440 Hz, Ogg Vorbis, 44.1 kHz stereo, 1.5 s
"${FF[@]}" -f lavfi -i "aevalsrc=0.5*sin(2*PI*440*t)|0.5*sin(2*PI*440*t):s=44100:d=1.5" \
    -c:a libvorbis -q:a 5 "${OUT}/stream_440.ogg"
# 660 Hz, MP3, 48 kHz mono, 1.5 s
"${FF[@]}" -f lavfi -i "aevalsrc=0.5*sin(2*PI*660*t):s=48000:d=1.5" \
    -c:a libmp3lame -b:a 128k "${OUT}/stream_660.mp3"
# 880 Hz, AIFF, 22.05 kHz stereo 16-bit, 0.5 s
"${FF[@]}" -f lavfi -i "aevalsrc=0.5*sin(2*PI*880*t)|0.5*sin(2*PI*880*t):s=22050:d=0.5" \
    -c:a pcm_s16be "${OUT}/sample_880.aiff"
# Real mod music, if the prepared game tree is there: the Arena mod's streams (Ogg Vorbis).
EXTRA="${OUT}/extra"
rm -rf "${EXTRA}"
if [ -d "${ROOT}/build/src/mods/arena/sound" ]; then
    mkdir -p "${EXTRA}"
    cp "${ROOT}/build/src/mods/arena/sound/"*.ogg "${EXTRA}/"
fi
ls -lR "${OUT}"
