#!/bin/bash
# guiinfo.sh: CGUIInfoManager's playing item changed and read by several threads (guiinfo_bench.cpp), on the build
# host, with the objects of a kodi.bin built by tsan-kodi.sh.
#
#   guiinfo.sh build <kt dir>                      the bench, compiled with the command of Kodi's main.cpp and linked
#                                                  with the objects of <kt dir> in its place: <kt dir>/guiinfo_bench
#   guiinfo.sh race <kt dir> <run dir> [ms]        every thread at once, under ThreadSanitizer (3000 ms), and the
#                                                  order of the changes; the reports sorted into <run dir>/sort.txt
#   guiinfo.sh windows <kt dir> <run dir> [ms]     the same with the interface (windows, a control, a list item, a
#                                                  condition), then the interpreter-lock and wait tests
#   guiinfo.sh shared <kt dir> <run dir> [ms]      what the interface shares with other threads (the info providers,
#                                                  System.FPS, the skin, an edit control's text, the skin's timers
#                                                  and includes), then the busy wait and the wait for a script
#   guiinfo.sh measure <kt dir> <run dir> [calls]  the time of the reads (<kt dir> built with TSAN_KODI_PLAIN=1),
#                                                  into <run dir>/measure.txt
#
# The bench runs with the loader of the build folder's sysroot and the libraries of its image's system tree (then
# the sysroot's, and the toolchain's libtsan), never the host's: where each library comes from is checked before.
# <run dir> is made by the run (it must not exist). REGRESS_LE_BUILD: the build folder. GUIINFO_CPU: the processor a
# measure is held to (the last one). GUIINFO_BENCH: the bench to run (<kt dir>/guiinfo_bench), for example a copy kept
# before <kt dir> was built again from another tree, to measure two trees in turns.
set -euo pipefail
trap 'echo "STOPPED at line $LINENO"' ERR
CMD=${1:?build, race, windows, shared or measure} KT=${2:?kt dir}
BF=${REGRESS_LE_BUILD:?REGRESS_LE_BUILD: the build folder}
HERE=$(cd "$(dirname "$0")" && pwd)
SYSROOT=$BF/toolchain/x86_64-libreelec-linux-gnu/sysroot
TCLIB=$BF/toolchain/x86_64-libreelec-linux-gnu/lib
LOADER=$SYSROOT/usr/lib/ld-linux-x86-64.so.2
export LC_ALL=C PATH=$BF/toolchain/bin:$PATH
SRC0=$(ls -d "$BF"/build/kodi-[0-9a-f]* | grep -v -- '-theme' | head -1)
SRC=$KT/src
BLD=$SRC/.x86_64-libreelec-linux-gnu
MODE=$(cat "$KT/mode" 2> /dev/null || echo thread)
[ -d "$BLD" ] && [ -f "$KT/commands0.txt" ] && [ -f "$KT/link.sh" ] || { echo "no tsan-kodi.sh build in $KT"; exit 1; }

case "$CMD" in
build)
  # the command of main.cpp.o, made as tsan-kodi.sh makes those of the other objects
  python3 -I - "$KT" "$SRC0" "$SRC" "$MODE" "$HERE/guiinfo_bench.cpp" "$LOADER" << 'PY'
import os, shlex, sys
kt, src0, src, mode, bench, loader = sys.argv[1:7]
bld0 = src0 + '/.x86_64-libreelec-linux-gnu'
lines = [l for l in open(os.path.join(kt, 'commands0.txt')).read().splitlines()
         if ' -c ' in l and l.rstrip().endswith('/xbmc/platform/posix/main.cpp')]
assert len(lines) == 1, 'one command for main.cpp: %d' % len(lines)
line = lines[0] if lines[0].startswith('cd ') else 'cd ' + shlex.quote(bld0) + ' && ' + lines[0]
d, cmd = line.split(' && ', 1)
a = shlex.split(cmd)
out = []
skip = 0
for i, t in enumerate(a):
    if skip:
        skip -= 1
        continue
    if t in ('-MT', '-MF'):
        skip = 1
        continue
    if t == '-MD' or t in ('-flto=16', '-flto', '-fno-fat-lto-objects', '-s'):
        continue
    if mode != 'plain' and t in ('-fomit-frame-pointer', '-O3', '-O2', '-Os'):
        continue
    out.append(t)
if mode != 'plain':
    out[1:1] = ['-O1', '-g1', '-fno-omit-frame-pointer', '-fsanitize=thread']
# the wait test needs CFrameMoveGuardExit, which an older tree does not have
if 'class CFrameMoveGuardExit' in open(os.path.join(src, 'xbmc/application/FrameMoveGuardLock.h')).read():
    out[1:1] = ['-DGUIINFO_HAS_EXIT=1']
i = out.index('-o')
out[i + 1] = os.path.join(kt, 'guiinfo_bench.o')
assert out[-2] == '-c'
out[-1] = bench
text = d + ' && ' + ' '.join(shlex.quote(t) for t in out)
open(os.path.join(kt, 'guiinfo-compile.sh'), 'w').write(text.replace(src0, src) + '\n')
# the link of kodi.bin, with the bench in place of main.cpp.o
link = open(os.path.join(kt, 'link.sh')).read().strip()
main_o = ' CMakeFiles/kodi.dir/xbmc/platform/posix/main.cpp.o '
assert link.count(main_o) == 1 and link.count(' -o kodi.bin ') == 1, 'the link of kodi.bin'
link = link.replace(main_o, ' ' + shlex.quote(os.path.join(kt, 'guiinfo_bench.o')) + ' ')
# started by the build folder's own loader (so that ThreadSanitizer names the bench's functions, which it does not when
# a loader is run with the bench as its argument)
link = link.replace(' -o kodi.bin ', ' -Wl,--dynamic-linker=' + shlex.quote(loader) + ' -o ' +
                    shlex.quote(os.path.join(kt, 'guiinfo_bench')) + ' ')
open(os.path.join(kt, 'guiinfo-link.sh'), 'w').write(link + '\n')
PY
  rm -f -- "$KT/guiinfo_bench.o" "$KT/guiinfo_bench"
  systemd-run --user --scope -q -p MemoryMax=6G -p MemorySwapMax=0 \
    bash -c "nice -n 19 bash '$KT/guiinfo-compile.sh' && cd '$BLD' && nice -n 19 bash '$KT/guiinfo-link.sh'" \
    > "$KT/guiinfo-build.log" 2>&1 < /dev/null || { tail -30 "$KT/guiinfo-build.log"; exit 1; }
  ls -l "$KT/guiinfo_bench"
  echo "GUIINFO-BUILT $MODE $(sha256sum < "$KT/guiinfo_bench" | cut -d' ' -f1)"
  ;;
race | windows | shared | measure)
  R=${3:?run dir}
  case "$R" in /?*/?*) ;; *) echo "refuse run dir $R (an absolute path below a folder)"; exit 1 ;; esac
  [ ! -e "$R" ] || { echo "$R exists: give a new run dir"; exit 1; }
  BENCH=${GUIINFO_BENCH:-$KT/guiinfo_bench}
  [ -x "$BENCH" ] || { echo "no bench $BENCH: guiinfo.sh build $KT"; exit 1; }
  if [ "$CMD" != measure ]; then
    [ "$MODE" != plain ] || { echo "$CMD needs a build with ThreadSanitizer"; exit 1; }
    ARG=${4:-3000}
  else
    [ "$MODE" = plain ] || { echo "measure needs a build without the sanitizer (TSAN_KODI_PLAIN=1)"; exit 1; }
    ARG=${4:-2000000}
  fi
  mkdir -p "$R/home"
  # Kodi's own files (special://xbmc) from the copy of the build, but the add-ons as the image has them (also those
  # that Kodi's source does not have); its user's (special://home) in the run dir
  for d in media system userdata; do ln -s "$SRC/$d" "$R/home/$d"; done
  if [ -d "$BF/image/system/usr/share/kodi/addons" ]; then
    ln -s "$BF/image/system/usr/share/kodi/addons" "$R/home/addons"
  else
    ln -s "$SRC/addons" "$R/home/addons"
  fi
  # the libraries of the image's system tree (made by make image), then the sysroot's, then the toolchain's libtsan
  LIBPATH=
  for d in "$BF/image/system/usr/lib" "$BF/image/system/usr/lib/pulseaudio" "$SYSROOT/usr/lib" \
    "$SYSROOT/usr/lib/pulseaudio" "$TCLIB"; do
    [ ! -d "$d" ] || LIBPATH=${LIBPATH:+$LIBPATH:}$d
  done
  # every library from the build folder, none from the host
  "$LOADER" --library-path "$LIBPATH" --list "$BENCH" > "$R/libraries.txt" 2>&1 || true
  if ! grep -q '=>' "$R/libraries.txt" || grep -q -e 'not found' -e 'error while loading' "$R/libraries.txt" ||
    grep '=>' "$R/libraries.txt" | grep -v -e "=> $BF/" | grep -q .; then
    echo "a library not from the build folder, or not found:"
    grep -e 'not found' -e 'error while loading' -e '=>' "$R/libraries.txt" | grep -v -e "=> $BF/" || true
    exit 1
  fi
  echo "libraries: $(grep -c '=>' "$R/libraries.txt"), all from the build folder"
  TSAN="log_path=$R/race:halt_on_error=0:report_thread_leaks=0:second_deadlock_stack=1:history_size=7"
  TSAN="$TSAN:exitcode=0:report_signal_unsafe=0:die_after_fork=0"
  PIN=()
  if [ "$CMD" = measure ]; then PIN=(taskset -c "${GUIINFO_CPU:-$(($(nproc) - 1))}"); fi
  echo "bench: $BENCH $(sha256sum < "$BENCH" | cut -d' ' -f1)" | tee "$R/bench.txt"
  rc=0
  systemd-run --user --scope -q -p MemoryMax=6G -p MemorySwapMax=0 \
    env -i PATH=/usr/bin:/bin HOME="$R/home" KODI_HOME="$R/home" TSAN_OPTIONS="$TSAN" \
    "${PIN[@]}" setarch "$(uname -m)" -R timeout 900 env LD_LIBRARY_PATH="$LIBPATH" "$BENCH" "$CMD" "$ARG" \
    > "$R/bench.log" 2>&1 < /dev/null || rc=$?
  echo "EXIT $rc" > "$R/exit.txt"
  grep '^BENCH\|^MEASURE' "$R/bench.log" || true
  echo "exit $rc"
  if [ "$CMD" != measure ]; then
    python3 -I "$HERE/guiinfo-sort.py" "$R" | tee "$R/sort.txt" | grep -v '^REPORT'
  else
    grep '^MEASURE' "$R/bench.log" > "$R/measure.txt" || true
  fi
  ;;
*)
  echo "build, race, windows, shared or measure"
  exit 1
  ;;
esac
