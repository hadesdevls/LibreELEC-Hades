#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# The patch connman-9005 (iwd is not told to forget a network that ConnMan has not seen yet):
#   wifi_autoconnect_test.sh <source of connman with the patches applied> <empty work folder> <build folder of LibreELEC> <system tree>
# Compiles the plugin of iwd with the compiler of the build, runs it with the libraries of the system tree against an iwd made
# in wifi_autoconnect.c. Ends with an error when a check fails: with the source as it was before it, those of a start.
set -e
[ $# = 4 ] && [ -f "$1/plugins/iwd.c" ] && [ -d "$3/toolchain" ] && mkdir -p "$2" || { sed -n '5,8p' "$0"; exit 2; }
src=$(cd "$1" && pwd) here=$(cd "$(dirname "$0")" && pwd) out=$(cd "$2" && pwd) tc=$3/toolchain sys=$4
gcc=$(echo "$tc"/bin/*-libreelec-linux-gnu-gcc) nm=$(echo "$tc"/bin/*-libreelec-linux-gnu-nm)
root=$(echo "$tc"/*-libreelec-linux-gnu/sysroot)
mkdir -p "$out/inc/connman"
cp "$src"/include/*.h "$out/inc/connman/"
[ -f "$out/inc/connman/version.h" ] || sed 's/@VERSION@/2.0/' "$src/include/version.h.in" >"$out/inc/connman/version.h"
: >"$out/config.h"
"$gcc" --sysroot="$root" -std=gnu11 -O2 -g -w -D_GNU_SOURCE -DVERSION='"2.0"' -DCONNMAN_PLUGIN_BUILTIN -c \
  -I"$out" -I"$out/inc" -I"$src" -I"$src/gdbus" -I"$root/usr/include/glib-2.0" -I"$root/usr/lib/glib-2.0/include" -I"$root/usr/include/dbus-1.0" \
  -I"$root/usr/lib/dbus-1.0/include" "$here/wifi_autoconnect.c" -o "$out/plugin.o"
"$nm" -u "$out/plugin.o" | awk '$2 ~ /^_*(connman|g_dbus)_/ { print "long " $2 "(void) { return 0; }" }' >"$out/rest.c"
"$gcc" --sysroot="$root" -w "$out/plugin.o" "$out/rest.c" -lglib-2.0 -ldbus-1 -o "$out/plugin"
"$sys/usr/lib/ld-linux-x86-64.so.2" --library-path "$sys/usr/lib" "$out/plugin"
