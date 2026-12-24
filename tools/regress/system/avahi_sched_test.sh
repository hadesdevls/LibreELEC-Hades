#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# The patches avahi-9053 and avahi-9054 (one datagram with thousands of distinct entries):
#   avahi_sched_test.sh <source of avahi 0.8 with the patches applied> <empty work folder>
# Ends with an error when a check fails: with the source as it was before them, the three of the time.
set -e
[ $# = 2 ] && [ -f "$1/avahi-core/query-sched.c" ] && mkdir -p "$2" || { sed -n '5,7p' "$0"; exit 2; }
src=$(cd "$1" && pwd) here=$(cd "$(dirname "$0")" && pwd) out=$(cd "$2" && pwd)
printf '%s\n' '#define HAVE_NETLINK 1' '#define GETTEXT_PACKAGE "avahi"' '#define AVAHI_LOCALEDIR "/"' '#define _GNU_SOURCE' >"$out/config.h"
common="address alternative domain error malloc strlst timeval utf8 i18n"
core="dns log rr util hashmap addr-util domain-util"
files=
for f in $common; do files+=" $src/avahi-common/$f.c"; done
for f in $core; do [ -f "$src/avahi-core/$f.c" ] && files+=" $src/avahi-core/$f.c"; done
gcc -std=gnu11 -O2 -g -fsanitize=address,undefined -w -DENABLE_NLS=0 -include config.h -I"$out" -I"$src" -I"$src/avahi-core" "$here/avahi_sched.c" $files -o "$out/sched_san"
gcc -std=gnu11 -O2 -w -DENABLE_NLS=0 -include config.h -I"$out" -I"$src" -I"$src/avahi-core" "$here/avahi_sched.c" $files -o "$out/sched"
# first with the sanitizers and no limit of time, then as it is built, 60 ms for each kind of entry
"$out/sched_san" 100000 >"$out/san.log" 2>&1 || { cat "$out/san.log"; exit 1; }
"$out/sched" 60
