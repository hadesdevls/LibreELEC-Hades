#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2027 LibreELEC Hades
#
# build.sh <Kodi tree> <out> <compiler and its flags>...: databases_test.cpp into <out>/t, with the SQLite of this machine.
# SQLITE: the folder with sqlite3.h
set -eu
K=$1 D=$2; shift 2
H=$(cd "$(dirname "$0")" && pwd)
python3 -I "$H/databases_gen.py" "$K" "$D"
ln -s "$SQLITE/sqlite3.h" "$D/"
objs=()
for s in "$D"/*.cpp "$H/databases_test.cpp"; do
  "$@" -DTARGET_POSIX -DTARGET_LINUX -I"$H" -I"$D" -isystem "$D/kodi" -isystem "$K/xbmc" -c "$s" -o "$D/$(basename "$s" .cpp).o" &
  while [ "$(jobs -rp | wc -l)" -ge 3 ]; do wait -n; done
  objs+=("$D/$(basename "$s" .cpp).o")
done
while [ -n "$(jobs -p)" ]; do wait -n; done
"$@" "${objs[@]}" -l:libsqlite3.so.0 -o "$D/t"
