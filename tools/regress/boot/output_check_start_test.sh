#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Host test of the check of the output for Dolby Vision at the start (output-check.sh of packages/sysutils/hades-diag/scripts,
# which hades-output-check.service runs before Kodi): on a Radeon RX 400, RX 500 or Vega the start checks by itself, once a
# notice said what the screen is going to do, and only where the check says that it is due; nobody else sees anything. What
# a person chose for the option of the boot menus counts, also from before 3.0 and where the menus lost it; not while Kodi
# has its safe picture; the picture of the start comes back after it. The paths of the script are moved into a folder; the
# check, hades-picture, internal-disks and sleep are of the test, answer as they are told and write down how they were
# called. The busybox of the image runs it.
#
# Usage: output_check_start_test.sh <busybox> <output-check.sh> <functions> <hades-output-check.service>
# Then each mutation of the script (one edit) must fail a check. Exit 0 when all is well, 1 when not, 2 when it could not run.
set -u
BB=${1:-}; OC=${2:-}; FU=${3:-}; UN=${4:-}
[ -x "$BB" ] && [ -f "$OC" ] && [ -f "$FU" ] && [ -f "$UN" ] ||
  { echo "usage: $0 <busybox> <output-check.sh> <functions> <hades-output-check.service>"; exit 2; }
[[ $BB = /* ]] || BB=$PWD/$BB
W=$(mktemp -d) || exit 2
trap 'rm -rf -- "$W"' EXIT
mkdir "$W/bb"
for a in $("$BB" --list); do ln -s "$BB" "$W/bb/$a"; done
rm -f "$W/bb/sleep"; printf '#!/bin/sh\necho "sleep $1" >> "$T/calls"\n' > "$W/bb/sleep"
cat > "$W/check" <<'EOF'
#!/bin/sh
# the check: --due answers $T/due (0 due, 1 not); --boot and a check asked for end as $T/ends says, with the report $T/makes
echo "check $*" | sed "s#$T##g" >> "$T/calls"
case " $* " in
  *" --restore "*) exit 0 ;;
  *" --due "*) exit "$(cat "$T/due" 2>/dev/null || echo 1)" ;;
esac
rc=$(cat "$T/ends" 2>/dev/null || echo 10)
[ -f "$T/makes" ] && cp "$T/makes" "$T/storage/.cache/hades-output-check/result.txt"
exit "$rc"
EOF
cat > "$W/picture" <<'EOF'
#!/bin/sh
echo "picture $*" | sed "s#$T##g" >> "$T/calls"
[ "$1 $2" != "show scene" ] || { cat > "$T/scene"; cat "$T/shows" 2>/dev/null || echo "ok fb0: the scene"; }
EOF
cat > "$W/disks" <<'EOF'
#!/bin/sh
echo "disks $*" >> "$T/calls"
[ $# = 2 ] && { cat "$T/option"; echo "a line more"; }
[ $# = 3 ] && echo "$3" > "$T/option"
exit 0
EOF
# systemd: the picture of the start is on its way for as many questions as $T/drawing says
cat > "$W/systemctl" <<'EOF'
#!/bin/sh
[ "$*" = "show --value -p Job hades-boot-picture.service" ] || { echo "systemctl $*" >> "$T/calls"; exit 1; }
n=$(cat "$T/drawing" 2>/dev/null || echo 0)
[ "$n" -gt 0 ] || { echo; exit 0; }
echo $((n - 1)) > "$T/drawing"; echo 41
[ "$n" -gt 1 ] || echo "drawn" >> "$T/calls"
EOF
rm -f "$W/bb/usleep"; printf '#!/bin/sh\nexit 0\n' > "$W/bb/usleep"
chmod +x "$W/bb/sleep" "$W/bb/usleep" "$W/check" "$W/picture" "$W/disks" "$W/systemctl"

place() {
  sed -e "s#/sys/#$T/sys/#g" -e "s#/storage/#$T/storage/#g" -e "s#/run/#$T/run/#g" -e "s#/dev/tty1#$T/tty1#g" \
    -e "s#/usr/bin/hades-picture#$W/picture#g" -e "s#/usr/lib/libreelec/internal-disks#$W/disks#g" \
    -e "s#/usr/lib/libreelec/functions#$T/functions#g" -e "s#/usr/lib/hades-diag/hades-output-check#$W/check#g" \
    -e "s#^L=/usr/lib/hades-diag#L=$T/lib#" -e "s#/usr/share/hades-picture#$T/kit#g" -e "s#/usr/bin/systemctl#$W/systemctl#g" -e "s#/flash#$T/flash#g" "$1" > "$2"
}

# A PC: $1 what the kernel says of the option (Y, N, - no amdgpu), $2 what the boot menus have
pc() {
  rm -rf "$W/t"; T=$W/t; export T
  mkdir -p "$T/sys/module/amdgpu/parameters" "$T/storage/.kodi/userdata/profiles/Ana" "$T/run" "$T/lib" "$T/kit/console" "$T/flash"
  ln -s "$W/check" "$T/lib/hades-output-check"
  [ "$1" = - ] || { echo "$1" > "$T/sys/module/amdgpu/parameters/dvbridge_dce"; echo none > "$T/sys/module/amdgpu/parameters/dvbridge_dce_input"; }
  echo "$2" > "$T/option"; : > "$T/calls"
  for l in en_gb es_mx; do printf '34848 %s title\n34849 %s line\n34850 another\n' $l $l > "$T/kit/console/$l"; done
  place "$SCRIPT" "$T/run.sh"; place "$FU" "$T/functions"
  O=$T/storage/.cache/hades-output-check; K=$T/storage/.cache/hades-boot-options/amdgpu.dvbridge_dce
}
start() { : > "$T/calls"; rm -f "$T/run/hades-dce-off"; PATH=$W/bb "$W/bb/ash" "$T/run.sh" > "$T/out" 2>&1; }
calls() { sed -e 's#/storage/.cache/hades-output-check/##g' "$T/calls" | tr '\n' '|'; }
report() { mkdir -p "$O"; printf 'result: %s\nsystem: x\n' "$1" > "$O/result.txt"; }
new() { [ -e "$O/new" ] && echo new || echo "no window"; }
check() {
  if [ "$2" = "$3" ]; then ok=$((ok + 1)); [ -n "$QUIET" ] || echo "ok   $1"
  else bad=$((bad + 1)); FIRST=${FIRST:-$1}; [ -n "$QUIET" ] || { echo "FAIL $1"; echo "     got:  $2"; echo "     want: $3"; }; fi
}
DUE="check --boot --due --out result.txt --marker by-itself"
RESTORE="check --restore result.txt"
BACK="picture fb fit /usr/share/splash/splash|picture show fit kodi /usr/share/splash/splash"
MADE="picture show scene kodi|sleep 8|picture release|check --boot --out result.txt --marker by-itself --fn-out function.txt|$BACK"
ASK="disks option amdgpu.dvbridge_dce"

all() {
  ok=0 bad=0 FIRST=
  # an RX 400 or RX 500 as it comes: the notice, the check, the picture of the start again, and what it measured written
  pc Y default; echo 0 > "$T/due"; printf 'result: exact\n' > "$T/makes"; start
  check "as it comes: the notice, long enough to be read, then the check, and what it measured" "$(calls)" "$DUE|$MADE|$ASK|$RESTORE|"
  check "as it comes: the notice says what is being done and what the screen does" \
    "$(grep -c '^card.*tv.*plain$\|^cardtitle.*34848$\|^cardline.*34849$\|^splash./usr/share/splash/splash.fit$' "$T/scene")" 4
  check "as it comes: no window of the settings" "$(new)" "no window"
  echo 1 > "$T/due"; start
  check "the next start: nothing on the screen, and no wait" "$(calls)" "$DUE|$RESTORE|"
  pc Y default; echo 0 > "$T/due"; echo 0 > "$T/ends"; start
  check "the display could not be taken: the picture of the start again, Kodi goes on" "$(calls)" "$DUE|$MADE|$RESTORE|"
  check "the display could not be taken: no window" "$(new)" "no window"
  pc Y default; echo 0 > "$T/due"; echo "no a display with no mode" > "$T/shows"; start
  check "no picture can be drawn: the console says it" "$(grep -c '    en_gb title$\|    en_gb line$' "$T/tty1")" 2
  # the picture of the start still on its way: only who is going to use the screen waits for it
  pc Y default; echo 0 > "$T/due"; echo 3 > "$T/drawing"; printf 'result: exact\n' > "$T/makes"; start
  check "the picture of the start on its way: the notice after it" "$(calls)" "$DUE|drawn|$MADE|$ASK|$RESTORE|"
  echo 1 > "$T/due"; echo 3 > "$T/drawing"; start
  check "nothing to check: Kodi does not wait for the picture of the start" "$(calls)$(cat "$T/drawing")" "$DUE|$RESTORE|3"
  pc - default; mkdir -p "$O"; : > "$O/request"; echo 3 > "$T/drawing"; printf 'result: exact\n' > "$T/makes"; start
  check "asked for in the settings, the picture of the start on its way: after it" "$(calls)" \
    "drawn|picture release|check --out result.txt --fn-out function.txt|$BACK|"
  pc - default; mkdir -p "$O"; : > "$O/request"; echo 400 > "$T/drawing"; start
  check "a picture of the start that never ends: 35 s, and the check goes on" "$(cat "$T/drawing")" 225
  check "the unit, and Kodi with it, does not wait for the picture of the start" \
    "$(sed -n 's/^After=//p' "$UNIT" | tr '\n' ' ')" "graphical.target hades-diag.service "
  # a card without the option, or with it off
  pc - default; start
  check "another card: nothing" "$(calls)" ""
  pc N default; start
  check "a Vega as it comes: nothing" "$(calls)" ""
  pc N off; mkdir -p "$O" "${K%/*}"; echo off > "$K"; report exact; start
  check "turned off: nothing" "$(calls)" ""
  # turned on by a person: the settings show the first report, and one that says something else
  pc Y on; echo 0 > "$T/due"; printf 'result: exact\n' > "$T/makes"; start
  check "turned on by a person: a window tells the first result" "$(new)" new
  rm "$O/new"; start
  check "turned on by a person: no window for the same result after an update" "$(new)" "no window"
  printf 'result: not-exact\n' > "$T/makes"; start
  check "turned on by a person: a window for another result" "$(new)" new
  # before 3.0, turned on, checked, and turned off again
  pc Y default; mkdir -p "$O"; echo key > "$O/auto"; echo 0 > "$T/due"; report exact; start
  check "turned off in 2.0.1: it stays off, in the menus from now on" "$(calls)" "$ASK|$ASK|$ASK off|"
  check "turned off in 2.0.1: what was chosen is kept, and the old file goes" "$(cat "$K"; ls "$O")" "off
result.txt"
  check "turned off in 2.0.1: the end of the unit does not write the path either" "$(ls "$T/run")" hades-dce-off
  sed -i 's/^Y$/N/' "$T/sys/module/amdgpu/parameters/dvbridge_dce"; start
  check "turned off in 2.0.1: the next start has nothing to do" "$(calls)" ""
  pc Y on; mkdir -p "$O"; echo key > "$O/auto"; echo 1 > "$T/due"; report exact; start
  check "turned on in 2.0.1: goes on" "$(calls)" "$ASK|$DUE|$RESTORE|"
  check "turned on in 2.0.1: nothing says off" "$(ls "$T/storage/.cache")" hades-output-check
  pc N default; mkdir -p "$O"; echo key > "$O/auto"; start
  check "a Vega turned off in 2.0.1: kept, for the day that it comes on" "$(cat "$K")" off
  # turned off, and an installer wrote the menus anew
  pc Y default; mkdir -p "${K%/*}"; echo off > "$K"; echo 0 > "$T/due"; report exact; start
  check "turned off, and the menus lost it: written again, and no check" "$(calls)" "$ASK|$ASK off|"
  pc Y on; mkdir -p "${K%/*}"; echo off > "$K"; echo 1 > "$T/due"; start
  check "turned on since in the menus: the menus count" "$(calls)" "$ASK|$DUE|$RESTORE|"
  # the safe picture of Kodi
  for f in run/hades-rescue/safe storage/.kodi/userdata/hades-signal-before-safe.txt \
    storage/.kodi/userdata/profiles/Ana/hades-signal-before-safe.txt; do
    pc Y default; mkdir -p "$T/${f%/*}"; : > "$T/$f"; echo 0 > "$T/due"; start
    check "the safe picture ($f): no test pictures, and the check not used up" "$(calls)" "$RESTORE|"
  done
  # asked for in the settings
  pc Y default; mkdir -p "$O"; : > "$O/request"; echo 0 > "$T/due"; echo 0 > "$T/ends"; printf 'result: exact\n' > "$T/makes"; start
  check "asked for in the settings: the whole check, without the notice" "$(calls)" \
    "picture release|check --out result.txt --fn-out function.txt|$BACK|$RESTORE|"
  check "asked for in the settings: its window, and the request gone" "$(ls "$O" | tr '\n' ' ')" "new result.txt "
  pc - default; mkdir -p "$O"; : > "$O/request"; echo 3 > "$T/ends"; start
  check "a check that ends badly on another card: it is said" "$(sed -n 1,2p "$O/result.txt" | tr '\n' ' ')$(new)" "result: not-judged reason: tool new"
  # the unit: how it ends
  pc Y default
  place "$UNIT" "$T/unit"
  sed -n "s/^ExecStopPost=-[^ ]* -c '\(.*\)'\$/\1/p" "$T/unit" > "$T/post"
  PATH=$W/bb "$W/bb/ash" "$T/post"
  check "the unit, whatever stopped it: the path as the report holds it" "$(calls)" "$RESTORE|"
  : > "$T/run/hades-dce-off"; : > "$T/calls"; PATH=$W/bb "$W/bb/ash" "$T/post"
  check "the unit where a person turned it off: no path" "$(calls)" ""
}

SCRIPT=$OC UNIT=$UN QUIET=
all
echo "output-check-start: $ok checks passed, $bad failed"
[ $bad = 0 ] || exit 1

r=0
mutation() { # <name> <what it is> <file> <text> <text instead>
  local f=$W/m.$1
  python3 -I - "$3" "$f" "$4" "$5" <<'EOF' || { echo "MUTATION $1 ($2) not applied"; r=1; return; }
import sys
s = open(sys.argv[1]).read()
if s.count(sys.argv[3]) != 1:
    sys.exit(1)
open(sys.argv[2], 'w').write(s.replace(sys.argv[3], sys.argv[4]))
EOF
  SCRIPT=$OC UNIT=$UN QUIET=1
  if [ "$3" = "$OC" ]; then SCRIPT=$f; else UNIT=$f; fi
  all
  if [ $bad -gt 0 ]; then echo "mutation $1 caught ($2): $bad failed, first: $FIRST"; else echo "MUTATION $1 ($2) not caught"; r=1; fi
}
mutation M1 "no notice" "$OC" '  notice
' ''
mutation M2 "the notice is not left to be read" "$OC" '  sleep 8
' ''
mutation M3 "the display is not let go of" "$OC" '  # (the check takes the display; one that it does not use keeps the notice)
  /usr/bin/hades-picture release
' ''
mutation M4 "the picture of the start does not come back" "$OC" '  picture_back
  # (10: ' '  # (10: '
mutation M5 "checked with the safe picture" "$OC" ' && ! safe_picture' ''
mutation M6 "the safe picture of a profile not seen" "$OC" '    /storage/.kodi/userdata/profiles/*/hades-signal-before-safe.txt; do' '    ; do'
mutation M7 "a window for everybody" "$OC" '[ "$(option_now)" = on ] && [ "$(result_now)"' '[ "$(result_now)"'
mutation M8 "a window after each update" "$OC" ' && [ "$(result_now)" != "$before" ]' ''
mutation M9 "what was turned off in 2.0.1 is forgotten" "$OC" 'echo off > $CHOSEN' ':'
mutation M10 "what was turned on in 2.0.1 is turned off" "$OC" '  if [ ! -s $CHOSEN ] && [ "$(option_now)" = default ]; then' '  if [ ! -s $CHOSEN ]; then'
mutation M11 "what was chosen counts over the menus" "$OC" '= off ] && [ "$(option_now)" = default ]; then' '= off ]; then'
mutation M12 "turned off, and checked all the same" "$OC" 'elif [ -n "$DCE" ] && [ -z "$off" ]' 'elif [ -n "$DCE" ]'
mutation M13 "turned off, and the path written" "$OC" '[ -n "$DCE" ] && [ -z "$off" ] && $L' '[ -n "$DCE" ] && $L'
mutation M14 "turned off, and the menus left without it" "$OC" '  /usr/lib/libreelec/internal-disks option $OPTION off
' ''
mutation M15 "the end of the unit writes the path all the same" "$UN" ' && [ ! -e /run/hades-dce-off ]' ''
mutation M16 "the end of the unit does not know that it was turned off" "$OC" '  : > /run/hades-dce-off
' ''
mutation M17 "the console says nothing" "$OC" '        screen_say "${told}" 34849
' ''
mutation M18 "the old file stays" "$OC" '  rm -f $C/auto
' ''
mutation M19 "every start waits for the picture of the start" "$UN" 'After=graphical.target hades-diag.service' \
  'After=graphical.target hades-diag.service hades-boot-picture.service'
mutation M20 "the notice does not wait for the picture of the start" "$OC" '  picture_drawn
  notice
' '  notice
'
mutation M21 "a check asked for does not wait for it" "$OC" '  picture_drawn
  # (it takes' '  # (it takes'
mutation M22 "waits for it without an end" "$OC" '[ $n -lt 175 ] && ' ''
mutation M23 "a start with nothing to check waits for it too" "$OC" 'ran=
if [ -e' 'ran=
picture_drawn
if [ -e'
exit $r
