#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# jobs_build.sh <kodi tree> <test> <out dir>: a test of the job manager, built against the tree into <out>/t
# (<out>/o: the objects and their logs), with the stubs beside this file and the logging stub of audio/stubs
#   jobmanager, jobmanager-tsan      Kodi's own xbmc/utils/test/TestJobManager.cpp, with googletest
#   largetexture, largetexture-tsan  largetexture_test.cpp: xbmc/GUILargeTextureManager.cpp over the job manager
#   cleaner, cleaner-tsan            cleaner_test.cpp: the cleaning of xbmc/TextureCache.cpp (cleaner_gen.py) over it
# The job manager and the threads of the tree (CThread, CEvent, the recursive mutex) are built as they are, with the
# address and undefined, or the thread sanitizer. Needs GT (googletest, its sources), GTO (its objects, gtest() of
# run-kodi-host.sh) and FMT (fmt's headers).
set -u
K=$1 t=$2 D=$3
J=$(cd "$(dirname "$0")" && pwd)
X=$K/xbmc
STB=$J/stubs AUDIOSTUBS=$J/../audio/stubs
case $t in
  *-tsan) san="-fsanitize=thread" ;;
  *) san="-fsanitize=address,undefined -fno-sanitize-recover=undefined" ;;
esac
mkdir -p "$D/o" || exit 1
cc=()
src=$D/src
limit=1
debug=
if [ -n "${REGRESS_JOBS_CACHE:-}" ]; then
  cc=("${REGRESS_LE_BUILD:?}/toolchain/bin/ccache")
  [[ -x ${cc[0]} && $REGRESS_JOBS_CACHE = /* && $X = /* && $D = /* ]] || exit 1
  cd "$D" && ln -sT "$X" xbmc || exit 1
  printf '%s\n' "$X" > o/inputs || exit 1
  X=xbmc
  src=src
  debug="-fdebug-prefix-map=$PWD=."
  for var in "${!CCACHE_@}"; do unset "$var" || exit 1; done
  export CCACHE_BASEDIR=$PWD CCACHE_DIR=$REGRESS_JOBS_CACHE/objects CCACHE_CONFIGPATH=/dev/null CCACHE_MAXSIZE=1G
  export CCACHE_NODIRECT=1 CCACHE_COMPILERCHECK=content
  limit=${RG_JOBS:-1}
  [[ $limit =~ ^[1-9][0-9]{0,2}$ ]] || exit 1
fi
I="-I$STB -I$AUDIOSTUBS -I$X -I$X/platform/linux -I$X/platform/posix -isystem $FMT"
CF="-std=c++20 -O1 -g -pthread $san -DTARGET_POSIX -DTARGET_LINUX -DFMT_HEADER_ONLY"
objs=""
n=0
pids=()
failed=0
for s in commons/Exception.cpp platform/posix/threads/RecursiveMutex.cpp threads/Thread.cpp threads/Event.cpp \
         platform/linux/threads/ThreadImplLinux.cpp jobs/JobManager.cpp; do
  n=$((n + 1))
  if (( n > limit )); then wait "${pids[n-limit-1]}" || failed=1; fi
  "${cc[@]}" g++ $CF $debug -w $I -c "$X/$s" -o "$D/o/$n.o" > "$D/o/$n.log" 2>&1 &
  pids+=("$!")
  objs="$objs $D/o/$n.o"
done
for i in "${!pids[@]}"; do
  if (( i + limit >= n )); then wait "${pids[i]}" || failed=1; fi
done
[ "$failed" = 0 ] || { echo "error: job manager sources"; cat "$D/o/"*.log; exit 1; }
case $t in
  jobmanager|jobmanager-tsan)
    "${cc[@]}" g++ $CF $debug -Wall -Wextra -Wno-unused-parameter $I -isystem "$GT" -c "$X/utils/test/TestJobManager.cpp" \
      -o "$D/o/test.o" > "$D/o/test.log" 2>&1 || { echo "error: TestJobManager.cpp"; cat "$D/o/test.log"; exit 1; }
    # shellcheck disable=SC2086
    g++ $san -pthread $objs "$D/o/test.o" "$GTO/main.o" "$GTO/gtest-all.o" -o "$D/t" ;;
  largetexture|largetexture-tsan)
    # (copied out of xbmc/, so that its includes in quotes find the stubs before the headers beside it)
    mkdir -p "$src" && cp "$X/GUILargeTextureManager.cpp" "$X/GUILargeTextureManager.h" "$src/" || exit 1
    "${cc[@]}" g++ $CF $debug -w $I -c "$src/GUILargeTextureManager.cpp" -o "$D/o/glt.o" > "$D/o/glt.log" 2>&1 ||
      { echo "error: GUILargeTextureManager.cpp"; cat "$D/o/glt.log"; exit 1; }
    # (the test's own warnings are errors; Kodi's headers are taken as the system's)
    "${cc[@]}" g++ $CF $debug -Wall -Wextra -Wshadow -Werror -I"$src" -I"$STB" -I"$AUDIOSTUBS" -isystem "$X" -isystem "$X/platform/linux" \
      -isystem "$X/platform/posix" -isystem "$FMT" -c "$J/largetexture_test.cpp" -o "$D/o/test.o" > "$D/o/test.log" 2>&1 ||
      { echo "error: largetexture_test.cpp"; cat "$D/o/test.log"; exit 1; }
    # shellcheck disable=SC2086
    g++ $san -pthread $objs "$D/o/glt.o" "$D/o/test.o" -o "$D/t" ;;
  cleaner|cleaner-tsan)
    python3 -I "$J/cleaner_gen.py" "$K" "$D/cleaner.inc" || exit 1
    for s in jobs/JobQueue.cpp threads/Timer.cpp; do
      "${cc[@]}" g++ $CF $debug -w $I -c "$X/$s" -o "$D/o/$(basename "$s" .cpp).o" > "$D/o/$(basename "$s" .cpp).log" 2>&1 ||
        { echo "error: $s"; cat "$D/o/$(basename "$s" .cpp).log"; exit 1; }
    done
    "${cc[@]}" g++ $CF $debug -Wall -Wextra -Wshadow -Werror -I"$D" -I"$STB" -I"$AUDIOSTUBS" -isystem "$X" -isystem "$X/platform/linux" \
      -isystem "$X/platform/posix" -isystem "$FMT" -c "$J/cleaner_test.cpp" -o "$D/o/test.o" > "$D/o/test.log" 2>&1 ||
      { echo "error: cleaner_test.cpp"; cat "$D/o/test.log"; exit 1; }
    # shellcheck disable=SC2086
    g++ $san -pthread $objs "$D/o/JobQueue.o" "$D/o/Timer.o" "$D/o/test.o" -o "$D/t" ;;
  *) echo "error: no test $t"; exit 1 ;;
esac
