#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2027 LibreELEC Hades
#
# build.sh <files|settings> <Kodi tree> <out> <compiler and its flags>...: safefile_test.cpp or kept_test.cpp into <out>/t,
# over the calls to the system that steps.h counts, stops and makes fail. XML: the folder with TinyXML and TinyXML2
set -eu
t=$1 K=$2 D=$3; shift 3
H=$(cd "$(dirname "$0")" && pwd) X=$K/xbmc
wrap=-Wl
for call in rename link unlink fsync ftruncate fchown fchmod fallocate pwrite open; do wrap=$wrap,--wrap=$call; done
# (without the checks of the C library, which call it by other names)
set -- "$@" -U_FORTIFY_SOURCE -DTARGET_POSIX -DTARGET_LINUX -I"$H" -isystem "$X"
if [ "$t" = files ]; then
  "$@" "$H/safefile_test.cpp" "$X/platform/posix/filesystem/SafeFile.cpp" $wrap -o "$D/t"
  exit
fi
python3 -I "$H/kept_gen.py" "$K" "$D"
mkdir "$D/inc"
ln -s "$XML/include/tinyxml.h" "$XML/include/tinyxml2.h" "$D/inc/"
objs=()
for s in "$D"/*.cpp "$H/kept_test.cpp" "$X/platform/posix/filesystem/SafeFile.cpp" "$X/utils/XmlSalvage.cpp"; do
  "$@" -I"$D" -isystem "$D/inc" -c "$s" -o "$D/$(basename "$s" .cpp).o" &
  while [ "$(jobs -rp | wc -l)" -ge 3 ]; do wait -n; done
  objs+=("$D/$(basename "$s" .cpp).o")
done
while [ -n "$(jobs -p)" ]; do wait -n; done
"$@" "${objs[@]}" "$XML/lib/libtinyxml.a" "$XML/lib/libtinyxml2.a" $wrap -o "$D/t"
