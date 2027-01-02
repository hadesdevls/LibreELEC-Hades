#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2027 LibreELEC Hades
#
# build.sh <Kodi tree> <out> <compiler and its flags>...: outside_test.cpp with the messenger, the threads and the JSON-RPC
# of the tree (outside_gen.py) into <out>/t. FMT: the headers of fmt
set -eu
K=$1 D=$2; shift 2
H=$(cd "$(dirname "$0")/.." && pwd) X=$K/xbmc
python3 -I "$H/outside/outside_gen.py" "$K" "$D"
kodi="-pthread -DTARGET_POSIX -DTARGET_LINUX -DFMT_HEADER_ONLY"
inc="-I$D -I$H/outside -I$H/jobs/stubs -I$H/audio/stubs -isystem $X -isystem $X/platform/linux -isystem $X/platform/posix -isystem $FMT"
objs=()
for s in "$D"/*.cpp "$X/utils/Variant.cpp" "$X/commons/Exception.cpp" "$X/platform/posix/threads/RecursiveMutex.cpp" \
         "$X/threads/Thread.cpp" "$X/threads/Event.cpp" "$X/platform/linux/threads/ThreadImplLinux.cpp"; do
  # (the code of Kodi with its own warnings, which are for the build of Kodi)
  "$@" -w -Wno-error $kodi $inc -I"$X" -c "$s" -o "$D/$(basename "$s" .cpp).o" &
  while [ "$(jobs -rp | wc -l)" -ge 3 ]; do wait -n; done
  objs+=("$D/$(basename "$s" .cpp).o")
done
"$@" $kodi $inc -c "$H/outside/outside_test.cpp" -o "$D/test.o"
while [ -n "$(jobs -p)" ]; do wait -n; done
"$@" -pthread "${objs[@]}" "$D/test.o" -o "$D/t"
