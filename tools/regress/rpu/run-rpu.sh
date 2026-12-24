#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
#
# run-rpu.sh: FFmpeg's Dolby Vision RPU parser on hand-made RPUs, with and without
# projects/Generic/patches/ffmpeg/ffmpeg-9935 (an RPU whose CRC32 holds is kept without its 0x80 terminator); and runs
# of RPUs through one context (rpu_crc_test.c) with ffmpeg-9980-20 (a damaged RPU is left aside where the CRC32s of
# the stream hold), without it, and with mutants of it.
#
# usage: run-rpu.sh <ffmpeg source> <ffmpeg host build> <work folder>
#   <ffmpeg source>      an unpacked FFmpeg of the build (build/ffmpeg-*), with or without ffmpeg-9935 and 9980-20
#   <ffmpeg host build>  its host build, with config.h and the static libavcodec.a and libavutil.a
#                        (build/ffmpeg-*/.x86_64-linux-gnu, made for hades-check)
#   <work folder>        empty or not there
# Both copies of the parser (dovi_rpudec.c, dovi_rpu.c and dovi_rpu.h, the rest of libavcodec linked in place)
# are built with AddressSanitizer and UndefinedBehaviorSanitizer and run on the same vectors
# (rpu_vectors.py, from the RPU of the check clips). The test holds only both ways: without the patch, the
# vectors of a missing terminator are rejected (so the test sees the fault), and with it every vector does what
# its column says. Last line: RPU-GROUP PASSED|FAILED.
set -euo pipefail
export LC_ALL=C TZ=UTC
HERE=$(cd "$(dirname "$0")" && pwd)
TREE=$(cd "$HERE/../../.." && pwd)
SRC=${1:?ffmpeg source}
HB=${2:?ffmpeg host build}
W=${3:?work folder}
PATCH=$(ls "$TREE"/projects/Generic/patches/ffmpeg/ffmpeg-9935-*.patch)
CRC=$(ls "$TREE"/projects/Generic/patches/ffmpeg/ffmpeg-9980-20-*.patch)
CLIPS=$TREE/packages/mediacenter/hades-check/clips
trap 'echo "run-rpu.sh: STOPPED at line $LINENO"; echo "RPU-GROUP FAILED"' ERR
for f in "$SRC/libavcodec/dovi_rpudec.c" "$HB/config.h" "$HB/libavcodec/libavcodec.a" "$HB/libavutil/libavutil.a" \
  "$PATCH" "$CRC" "$CLIPS/dovi.py"; do
  [ -f "$f" ] || { echo "run-rpu.sh: $f is missing"; exit 2; }
done
mkdir -p "$W"
[ -z "$(ls -A "$W")" ] || { echo "run-rpu.sh: $W is not empty"; exit 2; }

python3 -I -B "$HERE/rpu_vectors.py" --clips "$CLIPS" --out "$W/vectors.txt"

# the copies: libavcodec as symbolic links, the three files of the parser as files of their own
copy() { # <name> with|without [crc]
  local d=$W/$1
  mkdir -p "$d"
  cp -rs "$SRC/libavcodec" "$d/"
  for f in dovi_rpudec.c dovi_rpu.c dovi_rpu.h; do
    rm "$d/libavcodec/$f"
    cp "$SRC/libavcodec/$f" "$d/libavcodec/$f"
  done
  ! grep -q rpu_is_damaged "$d/libavcodec/dovi_rpudec.c" ||
    (cd "$d" && patch -s -R -p1 --fuzz=0 --no-backup-if-mismatch < "$CRC")
  if grep -q rpu_crc32_holds "$d/libavcodec/dovi_rpudec.c"; then
    [ "$2" = with ] || (cd "$d" && patch -s -R -p1 --fuzz=0 --no-backup-if-mismatch < "$PATCH")
  else
    [ "$2" = without ] || (cd "$d" && patch -s -p1 --fuzz=0 --no-backup-if-mismatch < "$PATCH")
  fi
  [ -z "${3:-}" ] || (cd "$d" && patch -s -p1 --fuzz=0 --no-backup-if-mismatch < "$CRC")
  if [ "$2" = with ]; then grep -q rpu_crc32_holds "$d/libavcodec/dovi_rpudec.c"; else ! grep -q rpu_crc32_holds "$d/libavcodec/dovi_rpudec.c"; fi
}
FLAGS="-std=c17 -g -O1 -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=undefined
  -D_ISOC11_SOURCE -D_FILE_OFFSET_BITS=64 -D_LARGEFILE_SOURCE -D_POSIX_C_SOURCE=200112 -D_XOPEN_SOURCE=600
  -DHAVE_AV_CONFIG_H -Wall -Werror=implicit-function-declaration -Werror=incompatible-pointer-types"
build() { # <name>
  local d=$W/$1
  # shellcheck disable=SC2086
  for f in dovi_rpudec dovi_rpu; do
    gcc $FLAGS -I"$d" -I"$HB" -I"$SRC" -c "$d/libavcodec/$f.c" -o "$d/$f.o"
  done
  local t
  for t in rpu_parse_test rpu_crc_test; do
    # shellcheck disable=SC2086
    gcc $FLAGS -I"$d" -I"$HB" -I"$SRC" -c "$HERE/$t.c" -o "$d/$t.o"
    # shellcheck disable=SC2086
    gcc $FLAGS -o "$d/$t" "$d/$t.o" "$d/dovi_rpudec.o" "$d/dovi_rpu.o" \
      "$HB/libavcodec/libavcodec.a" "$HB/libavutil/libavutil.a" -pthread -lm -latomic
  done
}
mutant() { # <name> <checks that must fail> <file> <python expression of the new text, s the old one>
  copy "$1" with crc
  python3 -I - "$W/$1/libavcodec/$3" "$4" << 'PY'
import sys
s = open(sys.argv[1]).read()
n = eval(sys.argv[2])
assert n != s, "the mutant changes nothing"
open(sys.argv[1], "w").write(n)
PY
  build "$1"
  fails "$1" "$2"
}
copy without without
copy with with
copy crc with crc
build without
build with
build crc

export ASAN_OPTIONS=detect_leaks=1:abort_on_error=1 UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1
verdict=PASSED
echo "== without ffmpeg-9935, against what it does today"
"$W/without/rpu_parse_test" "$W/vectors.txt" unpatched | tee "$W/without-unpatched.txt" || verdict=FAILED
echo "== without ffmpeg-9935, against what the patch makes it do (must fail)"
if "$W/without/rpu_parse_test" "$W/vectors.txt" patched > "$W/without-patched.txt"; then
  echo "the test does not see the missing patch"; verdict=FAILED
else
  grep -c ': FAIL$' "$W/without-patched.txt" | sed 's/^/failures, as it must: /'
  grep -q '^RPU-TEST FAILED' "$W/without-patched.txt" || verdict=FAILED
fi
echo "== with ffmpeg-9935"
"$W/with/rpu_parse_test" "$W/vectors.txt" patched | tee "$W/with-patched.txt" || verdict=FAILED
echo "== with ffmpeg-9935 and ffmpeg-9980-20: the same vectors, one RPU a context"
"$W/crc/rpu_parse_test" "$W/vectors.txt" patched > "$W/crc-patched.txt" || verdict=FAILED
tail -1 "$W/crc-patched.txt"
echo "== runs of RPUs with ffmpeg-9980-20"
"$W/crc/rpu_crc_test" "$W/vectors.txt" | tee "$W/crc-runs.txt" || verdict=FAILED
fails() { # <name> <checks that must fail>
  local n
  if "$W/$1/rpu_crc_test" "$W/vectors.txt" > "$W/$1-runs.txt"; then n=0; else n=$(grep -c '^FAIL: ' "$W/$1-runs.txt" || true); fi
  if [ "$n" = "$2" ]; then echo "$1: $n checks fail, as they must"; else
    echo "$1: $n checks fail, and $2 must"
    verdict=FAILED
  fi
}
fails with 6
mutant first-too 3 dovi_rpudec.c 's.replace("!s->crc_held || ", "")'
mutant for-ever 1 dovi_rpudec.c 's.replace(" || s->crc_failed >= RPU_CRC_FAILED_MAX", "")'
mutant never-again 2 dovi_rpudec.c 's.replace("        s->crc_failed = 0;\n", "")'
mutant after-the-header 3 dovi_rpudec.c 's.replace("return AVERROR_INVALIDDATA;\n    }\n\n    if ((ret = init", "{ ff_dovi_ctx_unref(s); return AVERROR_INVALIDDATA; }\n    }\n\n    if ((ret = init")'
mutant thread-forgets 1 dovi_rpu.c 's.replace("    s->crc_held = s0->crc_held;\n", "")'
echo "RPU-GROUP $verdict"
[ $verdict = PASSED ]
