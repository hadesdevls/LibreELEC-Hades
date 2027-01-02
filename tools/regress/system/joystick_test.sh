#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2027 LibreELEC Hades
#
# The controllers that appear late, in the joystick add-on with the patches of its recipe (joystick_test.cpp).
#   joystick_test.sh <source of peripheral.joystick with its patches> <empty work folder> <build folder of LibreELEC>
# Builds the add-on's manager and udev driver, as they are, with the compiler of the host and the headers of the build, over a
# kernel and a udev of the test, and runs them. Ends with an error when a check fails.
set -e
[ $# = 3 ] && [ -f "$1/src/api/JoystickManager.cpp" ] && [ -d "$3/toolchain" ] && mkdir -p "$2" || { sed -n '6,8p' "$0"; exit 2; }
here=$(cd "$(dirname "$0")" && pwd) src=$(cd "$1/src" && pwd) out=$(cd "$2" && pwd) root=$(echo "$3"/toolchain/*-libreelec-linux-gnu/sysroot)
mkdir -p "$out/inc"
ln -sfn "$root/usr/include/kodi" "$out/inc/kodi"
ln -sfn "$root/usr/include/libudev.h" "$out/inc/libudev.h"
W=-Wl
for f in open64 close read fstat64 ioctl; do W=$W,--wrap=$f; done
export TMPDIR=$out
g++ -std=c++20 -O1 -g -w -U_FORTIFY_SOURCE -fsanitize=address,undefined -fno-sanitize-recover=undefined -D_FILE_OFFSET_BITS=64 \
  -DHAVE_LIBUDEV=1 -DTARGET_LINUX -DTARGET_POSIX -DBUILD_KODI_ADDON -I "$src" -isystem "$out/inc" "$here/joystick_test.cpp" \
  "$src"/api/{IJoystickInterface,Joystick,JoystickManager,JoystickTranslator}.cpp $(ls "$src"/api/JoystickUtils.cpp 2>/dev/null || true) "$src"/api/udev/*.cpp \
  "$src"/log/Log.cpp "$src"/settings/Settings.cpp "$src"/log/LogConsole.cpp $W -pthread -o "$out/t"
ASAN_OPTIONS=detect_leaks=0 timeout 60 "$out/t"
