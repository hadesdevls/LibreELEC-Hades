#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A PC with a cable and Wi-Fi in one network (connman-9006 and the sysctl of packages/linux):
#   two_interfaces_test.sh <source of connman with the patches applied> <empty work folder> <build folder of LibreELEC> <system tree> <network.conf>
# Compiles what connman does to set an address with the compiler of the build, and runs it in a network of its own.
# Ends with an error when a check fails: without the patch, or without the sysctl.
set -e
[ $# = 5 ] && [ -f "$1/src/ipconfig.c" ] && [ -d "$3/toolchain" ] && mkdir -p "$2" || { sed -n '5,8p' "$0"; exit 2; }
src=$(cd "$1" && pwd) here=$(cd "$(dirname "$0")" && pwd) out=$(cd "$2" && pwd) tc=$3/toolchain sys=$4
gcc=$(echo "$tc"/bin/*-libreelec-linux-gnu-gcc) root=$(echo "$tc"/*-libreelec-linux-gnu/sysroot)
mkdir -p "$out/inc/connman"
cp "$src"/include/*.h "$out/inc/connman/"
[ -f "$out/inc/connman/version.h" ] || sed 's/@VERSION@/2.0/' "$src/include/version.h.in" >"$out/inc/connman/version.h"
printf "%s\n" "#define HAVE_STRUCT_IN6_PKTINFO_IPI6_ADDR 1" >"$out/config.h"
sed -n '/^static uint32_t network_route_metric(/,/^}$/p; /^int __connman_ipconfig_address_add(/,/^}$/p' "$src/src/ipconfig.c" >"$out/two_interfaces.h"
grep -q '^int __connman_ipconfig_address_add(' "$out/two_interfaces.h"
"$gcc" --sysroot="$root" -std=gnu11 -O2 -g -w -D_GNU_SOURCE -DVERSION='"2.0"' -DSTORAGEDIR='"/"' -DVPN_STORAGEDIR='"/"' -DCONFIGDIR='"/"' \
  -I"$out" -I"$out/inc" -I"$src" -I"$root/usr/include/glib-2.0" -I"$root/usr/lib/glib-2.0/include" -I"$root/usr/include/dbus-1.0" \
  -I"$root/usr/lib/dbus-1.0/include" "$here/two_interfaces.c" "$src"/src/{log,util,inet}.c "$src/src/shared/arp.c" \
  -lglib-2.0 -lresolv -ldl -o "$out/address"
printf '#!/bin/sh\nexec "%s" --library-path "%s" "%s" "$@"\n' "$sys/usr/lib/ld-linux-x86-64.so.2" "$sys/usr/lib" "$out/address" >"$out/run"
chmod +x "$out/run"
unshare -rn python3 -IB "$here/two_interfaces_test.py" "$out/run" "$5"
