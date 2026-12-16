#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# engine_build.sh <Kodi tree> <dir> <asan|tsan> <FFmpeg prefix> <googletest dir> <test>...: the audio engine of the
# tree (CActiveAE with its sink, its streams, their buffers and threads) on the simulated device of engine.h, linked
# with the tests given, into <dir>/t; FFmpeg built with the same sanitizer. A <test> is a file of this folder
# (engine_*.cpp) or one of the tree under xbmc/ (Kodi's own tests of the engine), -D<macro>, or -I<folder>, searched
# before the others for the headers of every source (the stubs of a test). Objects and the log in
# <dir> (build.log); the googletest objects are the shared ones of run-kodi-host.sh (main.o, gtest-all.o in
# $RG_SHARED/gtest, given as GTO), and the headers of fmt of the build folder (FMT).
set -u
K=$1 D=$2 kind=$3 FF=$4 GT=$5
shift 5
A=$(cd "$(dirname "$0")" && pwd)
X=$K/xbmc
case $kind in
  asan) san="-fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-sanitize=alignment,vptr" ;;
  tsan) san="-fsanitize=thread" ;;
  *) echo "engine_build.sh: no sanitizer $kind"; exit 2 ;;
esac
[ -f "${GTO:-}/main.o" ] && [ -f "$GTO/gtest-all.o" ] || { echo "engine_build.sh: no googletest objects in GTO"; exit 2; }
[ -f "${FMT:-}/fmt/format.h" ] || { echo "engine_build.sh: no fmt headers in FMT"; exit 2; }
mkdir -p "$D/o" "$D/gen/settings"
# the settings the engine reads, with the names of the tree
python3 -I -B "$A/gensettings.py" "$X/settings/Settings.h" "$D/gen/settings/Settings.h" || exit 1
defs=""
incs=""
list=$D/o/list
: > "$list"
AE=$X/cores/AudioEngine
for s in Engines/ActiveAE/ActiveAE.cpp Engines/ActiveAE/ActiveAESink.cpp Engines/ActiveAE/ActiveAEStream.cpp \
  Engines/ActiveAE/ActiveAEBuffer.cpp Engines/ActiveAE/ActiveAESound.cpp Engines/ActiveAE/ActiveAEFilter.cpp \
  Engines/ActiveAE/ActiveAEResampleFFMPEG.cpp AESinkFactory.cpp AEResampleFactory.cpp Encoders/AEEncoderFFmpeg.cpp \
  Sinks/AESinkNULL.cpp Utils/AEUtil.cpp Utils/AEChannelInfo.cpp Utils/AEStreamInfo.cpp Utils/AEBitstreamPacker.cpp \
  Utils/AEPackIEC61937.cpp Utils/AELimiter.cpp Utils/AEDeviceInfo.cpp Utils/PackerMAT.cpp; do
  echo "$AE/$s" >> "$list"
done
for s in commons/Exception.cpp utils/EndianSwap.cpp platform/linux/MemUtils.cpp utils/BitstreamReader.cpp \
  platform/posix/threads/RecursiveMutex.cpp threads/Thread.cpp threads/Event.cpp threads/Timer.cpp utils/ActorProtocol.cpp \
  platform/linux/threads/ThreadImplLinux.cpp; do
  echo "$X/$s" >> "$list"
done
echo "$A/engine_services.cpp" >> "$list"
for t in "$@"; do
  case $t in
    -D*) defs="$defs $t" ;;
    -I*) incs="$incs $t" ;;
    engine_*.cpp) echo "$A/$t" >> "$list" ;;
    *) echo "$X/$t" >> "$list" ;;
  esac
done
while read -r f; do [ -f "$f" ] || { echo "engine_build.sh: no $f"; exit 1; }; done < "$list"
I="$incs -I$D/gen -I$A/estubs -I$A/stubs -I$A -I$X -I$X/platform/linux -I$X/platform/posix -I$X/cores/VideoPlayer -isystem $FF/include -isystem $FMT -isystem $GT"
# (each object named by its place in the list: two sources may share a name)
cat > "$D/o/one.sh" << EOF
#!/bin/bash
n=\$(grep -n -x -F "\$1" "$list" | head -n 1 | cut -d: -f1)
nice -n 19 g++ -std=c++20 -O1 -g -w $san $defs -D__STDC_CONSTANT_MACROS -DFMT_HEADER_ONLY -DTARGET_POSIX -DTARGET_LINUX \
  -D_LARGEFILE64_SOURCE -pthread $I -c "\$1" -o "$D/o/\$n.o" > "$D/o/\$n.log" 2>&1 || { echo "FAILED \$1"; cat "$D/o/\$n.log"; exit 1; }
EOF
( cd "$X" && xargs -r -a "$list" -d '\n' -P "${RG_JOBS:-8}" -n 1 bash "$D/o/one.sh" ) || { echo "engine_build.sh: an object of the engine failed"; exit 1; }
objs=$(seq 1 "$(wc -l < "$list")" | sed "s#.*#$D/o/&.o#")
# shellcheck disable=SC2086
g++ $san $objs "$GTO/main.o" "$GTO/gtest-all.o" -L"$FF/lib" -lavfilter -lavformat -lavcodec -lswresample -lavutil -lm \
  -lpthread -o "$D/t" || { echo "engine_build.sh: the link failed"; exit 1; }
echo "engine_build.sh: $(wc -l < "$list") sources, $kind${defs:+,$defs}: $D/t"
