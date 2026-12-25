#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# The patch connman-9004 (a PC has its address 4 s sooner where the router forgot the one of the last time):
#   dhcp_reboot_test.sh <source of connman with the patches applied> <empty work folder> <build folder of LibreELEC> <system tree>
# Compiles gdhcp with the compiler of the build, runs it with the libraries of the system tree, in a network of its own.
# Ends with an error when a check fails: with the source as it was before it, released and deaf.
set -e
[ $# = 4 ] && [ -f "$1/gdhcp/client.c" ] && [ -d "$3/toolchain" ] && mkdir -p "$2" || { sed -n '5,8p' "$0"; exit 2; }
src=$(cd "$1" && pwd) here=$(cd "$(dirname "$0")" && pwd) out=$(cd "$2" && pwd) tc=$3/toolchain sys=$4
gcc=$(echo "$tc"/bin/*-libreelec-linux-gnu-gcc) root=$(echo "$tc"/*-libreelec-linux-gnu/sysroot)
mkdir -p "$out/inc/connman"
cp "$src"/include/*.h "$out/inc/connman/"
[ -f "$out/inc/connman/version.h" ] || sed 's/@VERSION@/2.0/' "$src/include/version.h.in" >"$out/inc/connman/version.h"
printf "%s\n" "#define HAVE_STRUCT_IN6_PKTINFO_IPI6_ADDR 1" >"$out/config.h"
"$gcc" --sysroot="$root" -std=gnu11 -O2 -g -w -D_GNU_SOURCE -DVERSION='"2.0"' -DSTORAGEDIR='"/"' -DVPN_STORAGEDIR='"/"' -DCONFIGDIR='"/"' \
  -I"$out" -I"$out/inc" -I"$src" -I"$src/gdhcp" -I"$root/usr/include/glib-2.0" -I"$root/usr/lib/glib-2.0/include" -I"$root/usr/include/dbus-1.0" \
  -I"$root/usr/lib/dbus-1.0/include" "$here/dhcp_reboot.c" "$src"/gdhcp/{client,common}.c "$src"/src/{log,util,inet}.c \
  "$src/src/shared/arp.c" -lglib-2.0 -lresolv -ldl -o "$out/client"
printf '#!/bin/sh\nexec "%s" --library-path "%s" "%s" "$@"\n' "$sys/usr/lib/ld-linux-x86-64.so.2" "$sys/usr/lib" "$out/client" >"$out/run"
chmod +x "$out/run"
unshare -rn python3 -IB "$here/dhcp_reboot_test.py" "$out/run"
