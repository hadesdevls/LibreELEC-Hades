#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# run-hdrstill.sh: the stills of HDR photos of Kodi (xbmc/pictures/HdrStill.cpp) on the build host, with FFmpeg's own
# programs. Host test only; nothing of it goes into an image.
#   1. mkheif.py makes HEIF photos of known codes (PQ, HLG, a grid of PQ) with the build's x265:host;
#   2. hdrstill_make (HdrStill.cpp of the Kodi tree given and hdrstill_make.cpp) makes stills of them;
#   3. hdrstill_tests.py reads them with ffprobe and ffmpeg (ffmpeg:host of the build): S1 to S4, and the same with
#      MUTATE=1, which must fail.
# usage: run-hdrstill.sh <Kodi tree> <FFmpeg prefix with headers and static libraries> <work dir>
#   (the build folder of LibreELEC gives x265, ffmpeg and ffprobe: toolchain/lib/hades-check/bin, and the clips of
#   packages/mediacenter/hades-check; REGRESS_LE_BUILD names it)
set -uo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
KODI=${1:?Kodi tree} FFP=${2:?FFmpeg prefix} WORK=${3:?work dir}
LEB=${REGRESS_LE_BUILD:?the LibreELEC build folder}
T=$LEB/toolchain/lib/hades-check/bin
CLIPS=$HERE/../../../packages/mediacenter/hades-check/clips
mkdir -p "$WORK"
python3 -I -B "$HERE/mkheif.py" "$CLIPS" "$T/x265" "$WORK/heif" > "$WORK/mkheif.log" 2>&1 || { echo "FAIL: mkheif"; exit 1; }
LIBS=$(PKG_CONFIG_PATH=$FFP/lib/pkgconfig pkg-config --static --libs libavformat libavcodec libswscale libavutil)
# shellcheck disable=SC2086
g++ -std=c++17 -O1 -Wall -Wextra -I"$KODI/xbmc/pictures" -I"$FFP/include" -o "$WORK/hdrstill_make" \
  "$KODI/xbmc/pictures/HdrStill.cpp" "$HERE/hdrstill_make.cpp" $LIBS > "$WORK/build.log" 2>&1 || { echo "FAIL: build"; exit 1; }
rc=0
python3 -I -B "$HERE/hdrstill_tests.py" "$WORK/hdrstill_make" "$WORK/heif" "$T/ffmpeg" "$T/ffprobe" "$WORK/s" > "$WORK/run.log" 2>&1 || rc=1
MUTATE=1 python3 -I -B "$HERE/hdrstill_tests.py" "$WORK/hdrstill_make" "$WORK/heif" "$T/ffmpeg" "$T/ffprobe" "$WORK/m" > "$WORK/mut.log" 2>&1
m=$?
echo "tests: $(tail -n 1 "$WORK/run.log"); mutant: $(tail -n 1 "$WORK/mut.log")"
[ $rc = 0 ] && [ $m != 0 ] && echo "HDRSTILL-PASSED" || { echo "HDRSTILL-FAILED"; exit 1; }
