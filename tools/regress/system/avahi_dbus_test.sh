#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# The patches avahi-9055 and avahi-9056 (what other programs of the system bus can do to avahi):
#   avahi_dbus_test.sh <source of avahi 0.8 with the patches applied> <empty work folder> <build folder of LibreELEC> <system tree>
# Compiles with the compiler of the build and runs with the libraries of the system tree and its dbus-daemon, on a bus of
# its own in the work folder. Ends with an error when a check fails: with the source as it was before them, 3a, 3b, 3c, 4b and 4c.
set -e
[ $# = 4 ] && [ -f "$1/avahi-client/client.c" ] && [ -d "$3/toolchain" ] && mkdir -p "$2" || { sed -n '5,8p' "$0"; exit 2; }
src=$(cd "$1" && pwd) here=$(cd "$(dirname "$0")" && pwd) out=$(cd "$2" && pwd) tc=$3/toolchain sys=$4
gcc=$(echo "$tc"/bin/*-libreelec-linux-gnu-gcc) root=$(echo "$tc"/*-libreelec-linux-gnu/sysroot)
run() { "$sys/usr/lib/ld-linux-x86-64.so.2" --library-path "$sys/usr/lib" "$@"; }
printf '%s\n' '#define HAVE_DBUS_BUS_GET_PRIVATE 1' '#define HAVE_DBUS_CONNECTION_CLOSE 1' '#define HAVE_STRLCPY 1' '#define GETTEXT_PACKAGE "avahi"' \
  '#define AVAHI_LOCALEDIR "/"' '#define _GNU_SOURCE' >"$out/config.h"
files="$here/avahi_dbus.c $src/avahi-daemon/dbus-entry-group.c $src/avahi-common/dbus.c $src/avahi-common/dbus-watch-glue.c"
for f in client entrygroup browser resolver xdg-config check-nss; do files+=" $src/avahi-client/$f.c"; done
for f in address alternative domain error malloc rlist simple-watch strlst timeval utf8 i18n; do files+=" $src/avahi-common/$f.c"; done
# (read_strlst of the daemon is in the file of its answers, which the test has of its own)
sed -n '/^int avahi_dbus_read_rdata/,/^}/p; /^int avahi_dbus_read_strlst/,/^}/p' "$src/avahi-daemon/dbus-util.c" >"$out/read.inc"
printf '%s\n' '#include <string.h>' '#include <avahi-common/malloc.h>' '#include "dbus-util.h"' '#include "dbus-internal.h"' \
  '#include <avahi-core/log.h>' '#include "read.inc"' >"$out/read.c"
# (what else the daemon has behind this file, and none of it is called here)
{ printf "%s\n" "#include <stdlib.h>" "void avahi_log_debug(void) {}"
  for f in avahi_dbus_{handle_introspect,respond_boolean,respond_int32} avahi_log_{error,warn} avahi_rdata_parse \
    avahi_record_{new_full,unref} avahi_s_entry_group_{free,commit,reset,is_empty,get_state} \
    avahi_server_{errno,add,add_address,update_service_txt_strlst}; do
    echo "void $f(void) { abort(); }"
  done; } >"$out/rest.c"
"$gcc" --sysroot="$root" -std=gnu11 -O2 -g -w -DENABLE_NLS=0 -include config.h -I"$out" -I"$src" -I"$src/avahi-daemon" -I"$src/avahi-client" \
  -I"$root/usr/include/dbus-1.0" -I"$root/usr/lib/dbus-1.0/include" $files "$out/read.c" "$out/rest.c" -ldbus-1 -o "$out/dbus"
# the policy of the system bus (dbus's system.conf), and for the name of avahi the one of avahi-dbus.conf
cat >"$out/bus.conf" <<X
<!DOCTYPE busconfig PUBLIC "-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN" "http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd">
<busconfig>
  <type>system</type>
  <listen>unix:path=$out/bus</listen>
  <auth>EXTERNAL</auth>
  <policy context="default">
    <allow user="*"/>
    <deny own="*"/>
    <deny send_type="method_call"/>
    <allow send_type="signal"/>
    <allow send_requested_reply="true" send_type="method_return"/>
    <allow send_requested_reply="true" send_type="error"/>
    <allow receive_type="method_call"/>
    <allow receive_type="method_return"/>
    <allow receive_type="error"/>
    <allow receive_type="signal"/>
    <allow send_destination="org.freedesktop.DBus" send_interface="org.freedesktop.DBus"/>
    <allow own="org.freedesktop.Avahi"/>
    <allow send_destination="org.freedesktop.Avahi"/>
  </policy>
</busconfig>
X
# (not with run: the shell that a function gets in the background would be the one to end, and the daemon would stay)
"$sys/usr/lib/ld-linux-x86-64.so.2" --library-path "$sys/usr/lib" \
  "$sys/usr/bin/dbus-daemon" --config-file="$out/bus.conf" --nofork --nopidfile >"$out/bus.log" 2>&1 &
trap "kill $! 2>/dev/null; wait 2>/dev/null" EXIT
for i in $(seq 50); do [ -S "$out/bus" ] && break; sleep 0.1; done
[ -S "$out/bus" ] || { cat "$out/bus.log"; exit 2; }
e=0
DBUS_SYSTEM_BUS_ADDRESS=unix:path=$out/bus run "$out/dbus" client || e=1
run "$out/dbus" group || e=1
exit $e
