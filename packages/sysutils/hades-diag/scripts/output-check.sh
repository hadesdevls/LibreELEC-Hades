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
# On AMD DCE (Radeon RX 400 and RX 500, which have the tunnel by themselves, and Vega where "Dolby Vision on this Radeon"
# is on) the kernel refuses the tunnel until a check chooses the input path of its pipe (amdgpu.dvbridge_dce_input).
# Without a request, the tool makes the check by itself (--boot), with a display that takes Dolby Vision and where no
# report holds for this kernel, this card and these parameters: at the first start with one, and at the first one after
# an update, which brings another kernel. The file by-itself keeps for which it was tried, and how often. A notice says
# first what the screen is going to do; everybody else sees nothing of it and waits for nothing. At every start the input
# path is written as the report holds it, the one it measured exact or none (--restore; also after the unit stops,
# whatever stopped it).
C=/storage/.cache/hades-output-check
L=/usr/lib/hades-diag
SPLASH=/usr/share/splash/splash
OPTION=amdgpu.dvbridge_dce
# (a choice of a person that the boot menus lost: internal-disks keeps it here)
CHOSEN=/storage/.cache/hades-boot-options/$OPTION

# What the boot menus have of the option: on, off, default (nobody chose: as the card has it), mixed...
option_now() {
  /usr/lib/libreelec/internal-disks option $OPTION 2>/dev/null | head -n 1
}

# The result of the last report: exact, not-exact, not-judged, unavailable
result_now() {
  sed -n 's/^result: //p' $C/result.txt 2>/dev/null | head -n 1
}

# The picture of the start on the screen again, until Kodi shows its own: the check leaves its display off. Through the
# frame buffer, which lights every display; then each display has its own picture where they differ (hades-picture)
picture_back() {
  /usr/bin/hades-picture fb fit $SPLASH > /dev/null 2>&1
  /usr/bin/hades-picture show fit kodi $SPLASH > /dev/null 2>&1
}

# The picture of the start may still be on its way (hades-boot-picture.service), and would be drawn over the check: it is
# waited for here, just before the screen is used, 35 s at most, and never by a start that has nothing to check
picture_drawn() {
  n=0
  while [ $n -lt 175 ] && [ -n "$(/usr/bin/systemctl show --value -p Job hades-boot-picture.service 2>/dev/null)" ]; do
    n=$((n + 1)); usleep 200000
  done
}

# What the screen is going to do, on every display, long enough to be read; on the console where no picture can be drawn
notice() {
  . /usr/lib/libreelec/functions
  screen_new card "$(screen_lang)"
  screen_line splash $SPLASH fit
  screen_line card tv plain
  screen_line cardtitle 34848
  screen_line cardline 34849
  said="$(printf '%s' "$SCREEN_HEAD" | /usr/bin/hades-picture show scene kodi 2>&1)"
  case "$said" in
    ok*) ;;
    *)
      told=$(screen_told)
      {
        printf '\033[?25l\033[2J\033[H\n\n\n'
        screen_say "${told}" 34848
        screen_say "${told}" 34849
      } > /dev/tty1 2>/dev/null
      ;;
  esac
  echo "hades-output-check: the notice of the check: $said"
  sleep 8
  # (the check takes the display; one that it does not use keeps the notice)
  /usr/bin/hades-picture release
}

# Kodi starts with the safe picture, or is about to, because somebody saw no picture (HadesSafeSignalKodi.cpp of Kodi):
# not the moment to show test pictures
safe_picture() {
  for f in /run/hades-rescue/safe /storage/.kodi/userdata/hades-signal-before-safe.txt \
    /storage/.kodi/userdata/profiles/*/hades-signal-before-safe.txt; do
    [ -e "$f" ] && return 0
  done
  return 1
}

DCE=
case "$(cat /sys/module/amdgpu/parameters/dvbridge_dce 2>/dev/null)" in
  Y|y|1) [ -e /sys/module/amdgpu/parameters/dvbridge_dce_input ] && DCE=1 ;;
esac

# Until 2.0.1 the option was off until a person turned it on, and only then did the start check by itself and leave the
# file auto. Where that file is and the menus do not have the option on, it was turned off again: it stays off
if [ -e $C/auto ]; then
  if [ ! -s $CHOSEN ] && [ "$(option_now)" = default ]; then
    mkdir -p ${CHOSEN%/*} && echo off > $CHOSEN
  fi
  rm -f $C/auto
fi
# Turned off by a person, and lost by the boot menus (an installer writes them anew): written there again for the next
# start, and in this one nothing is checked and no input path is written, so the kernel refuses the tunnel
off=
if [ -n "$DCE" ] && [ "$(cat $CHOSEN 2>/dev/null)" = off ] && [ "$(option_now)" = default ]; then
  off=1
  : > /run/hades-dce-off
  /usr/lib/libreelec/internal-disks option $OPTION off
fi

ran=
if [ -e $C/request ]; then
  rm -f $C/request $C/new $C/function.txt
  mkdir -p $C
  picture_drawn
  # (it takes the display, which a picture of the start may hold until Kodi starts)
  /usr/bin/hades-picture release
  # (the tool stops itself after 90 s, and the function of each component, where it measures it, 180 s after that; on
  # DCE, 90 s for each of three input paths: the unit gives this 600)
  $L/hades-output-check --out $C/result.txt --fn-out $C/function.txt > /dev/null 2>&1
  rc=$?
  picture_back
  if [ $rc -ne 0 ] || [ ! -s $C/result.txt ]; then
    printf 'result: not-judged\nreason: tool\nsummary: the check did not finish (exit status %s)\nmeaning: nothing was measured.\n' "$rc" > $C/result.txt
  fi
  touch $C/new
  ran=1
elif [ -n "$DCE" ] && [ -z "$off" ] && ! safe_picture && mkdir -p $C &&
  $L/hades-output-check --boot --due --out $C/result.txt --marker $C/by-itself > /dev/null 2>&1; then
  # (--due: 0 where the check by itself is due, counted from then on, without taking the display)
  before=$(result_now)
  picture_drawn
  notice
  $L/hades-output-check --boot --out $C/result.txt --marker $C/by-itself --fn-out $C/function.txt > /dev/null 2>&1
  rc=$?
  picture_back
  # (10: it changed the mode and wrote its report; otherwise the report is as it was)
  if [ $rc -eq 10 ]; then
    ran=1
    # (the settings show the report where a person turned the option on, who waits for it, and only when it says something
    # new; the others can read it in "Check the Dolby Vision output")
    [ "$(option_now)" = on ] && [ "$(result_now)" != "$before" ] && touch $C/new
  fi
fi
[ -n "$DCE" ] && [ -z "$off" ] && $L/hades-output-check --restore $C/result.txt > /dev/null 2>&1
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
