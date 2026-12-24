#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Save explicit accounting from inside a dedicated cgroup even on test failure.
set -uo pipefail
cg=/sys/fs/cgroup$(cut -d: -f3 /proc/self/cgroup)
test -r "$cg/memory.peak" || exit 2
[[ $REGRESS_JOBS =~ ^[1-8]$ ]] || exit 2
read -r quota period <"$cg/cpu.max" || exit 2
[[ $quota =~ ^[1-9][0-9]*$ && $period =~ ^[1-9][0-9]*$ ]] || exit 2
(( quota == REGRESS_JOBS * period )) || exit 2
case ${REGRESS_WORK##*/} in
  fel|dvbridge-render) high=$((5888 * 1024 * 1024)) ;;
  *) high=$((5 * 1024 * 1024 * 1024)) ;;
esac
test "$(cat "$cg/memory.high")" = "$high" || exit 2
test "$(cat "$cg/memory.max")" = 6442450944 || exit 2
test "$(cat "$cg/memory.swap.max")" = 0 || exit 2
printf '%s\n' "$cg" >"$REGRESS_WORK/cgroup"
bash "$@" </dev/null
rc=$?
for f in memory.high memory.max memory.swap.max memory.peak memory.swap.peak memory.events cpu.stat cpu.max; do
  cat "$cg/$f" >"$REGRESS_WORK/$f" || exit 2
done
test "$(cat "$REGRESS_WORK/memory.high")" = "$high" || exit 2
exit "$rc"
