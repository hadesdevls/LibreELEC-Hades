#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# Hades: the check of the output for Dolby Vision (hades-output-check), made once when the settings asked for it
# (System > Check this setup, "Check the Dolby Vision output": the file request below, then Kodi started again).
# hades-output-check.service runs this before Kodi starts, and Kodi waits for it; it is started only where there is a
# request or the kernel has the input path of the tunnel on AMD DCE (its conditions), and without a request a start
# that has nothing to do here costs a read of two parameters. The request goes first, so that a check that fails is not
# made again at the next start. The report goes to result.txt below and the file new tells the settings to show it once
# Kodi is back; the tool also writes its result line to the kernel log. Where it finds the output not exact, it also
# measures the function of each component, whose table of CRCs goes to function.txt (collect.sh puts it in the report
# of the diagnostics after result.txt). With the diagnostics on, both go into the folder of this start too
# (output-check/, through their filter).
#
# On AMD DCE (Radeon RX 400, RX 500 and Vega, with amdgpu.dvbridge_dce=1, "Dolby Vision on this Radeon (experimental)")
# the kernel refuses the tunnel until a check chooses the input path of its pipe (amdgpu.dvbridge_dce_input). Without a
# request, the tool makes the check by itself once where no report holds for this kernel, this card and these
# parameters (--boot; the file auto keeps what it was made for); and at every start the input path is written as the
# report holds it, the one it measured exact or none (--restore; also after the unit stops, whatever stopped it).
C=/storage/.cache/hades-output-check
L=/usr/lib/hades-diag
DCE=
case "$(cat /sys/module/amdgpu/parameters/dvbridge_dce 2>/dev/null)" in
  Y|y|1) [ -e /sys/module/amdgpu/parameters/dvbridge_dce_input ] && DCE=1 ;;
esac
ran=
if [ -e $C/request ]; then
  rm -f $C/request $C/new $C/function.txt
  mkdir -p $C
  # (it takes the display, which a picture of the start may hold until Kodi starts)
  /usr/bin/hades-picture release
  # (the tool stops itself after 90 s, and the function of each component, where it measures it, 180 s after that; on
  # DCE, 90 s for each of three input paths: the unit gives this 600)
  $L/hades-output-check --out $C/result.txt --fn-out $C/function.txt > /dev/null 2>&1
  rc=$?
  if [ $rc -ne 0 ] || [ ! -s $C/result.txt ]; then
    printf 'result: not-judged\nreason: tool\nsummary: the check did not finish (exit status %s)\nmeaning: nothing was measured.\n' "$rc" > $C/result.txt
  fi
  touch $C/new
  ran=1
elif [ -n "$DCE" ] && $L/hades-output-check --boot --due --out $C/result.txt --marker $C/auto > /dev/null 2>&1; then
  # (--due: 0 where the check by itself is due, without taking the display; the picture of the start is released only
  # then)
  mkdir -p $C
  /usr/bin/hades-picture release
  $L/hades-output-check --boot --out $C/result.txt --marker $C/auto --fn-out $C/function.txt > /dev/null 2>&1
  # (10: it changed the mode and wrote its report; otherwise the report is as it was)
  [ $? -eq 10 ] && touch $C/new && ran=1
fi
[ -n "$DCE" ] && $L/hades-output-check --restore $C/result.txt > /dev/null 2>&1
[ -n "$ran" ] || exit 0

# Into the folder of this start of the diagnostics, through their filter, while they are on
ls /flash 2>/dev/null | grep -qi '^diag-on' || exit 0
D=/flash/hades-diag
R=$L/redact.sh
[ -f $R ] && [ -s /run/hades-diag-start ] || exit 0
. $L/folder.sh
H=start-$(cat /run/hades-diag-start)
T=/tmp/hades-output-check
S=$(date -u +%H%M%S)
rm -rf $T $T.filtered
mkdir -p $T && cp $C/result.txt $T/output-check-$S.txt || { rm -rf $T; exit 0; }
[ -s $C/function.txt ] && cp $C/function.txt $T/function-$S.txt
sh $R tree $T $T.filtered || { rm -rf $T $T.filtered; exit 0; }
# (one writer of the boot partition at a time, as collect.sh and watch-dv.sh; 128 MiB are always left free)
n=0
while ! mkdir /run/hades-flash.lock 2>/dev/null; do
  n=$((n + 1)); [ $n -le 60 ] || { rm -rf $T $T.filtered; exit 0; }; sleep 1
done
if mount -o remount,rw /flash; then
  if [ "$(df -k /flash 2>/dev/null | awk 'END { print $4 + 0 }')" -gt 131072 ] && own_start $H; then
    mkdir -p $D/$H/output-check && cp $T.filtered/output-check-*.txt $D/$H/output-check/ && echo $FILTERED > $D/$H/.filtered
    [ -f $T.filtered/function-$S.txt ] && cp $T.filtered/function-$S.txt $D/$H/output-check/
  fi
  mount -o remount,ro /flash
fi
rmdir /run/hades-flash.lock 2>/dev/null
rm -rf $T $T.filtered
exit 0
