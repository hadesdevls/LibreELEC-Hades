#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# confirm_init_test.sh <busybox> <init> <work folder> <hades-verity> <functions>
#
# (2.0) What the init counts of the attempts at the code of hades-confirm: hades_confirm and its helpers in
# packages/sysutils/busybox/scripts/init, with the busybox given: the one of the initramfs, which runs the init (it has
# fewer applets and options than the system's: no head -c, no cut). The functions are taken from the init (each from
# "<name>() {" to its first "}" alone) with their absolute paths (/proc/mounts, /sysroot, /flash, /storage, /tmp) moved
# under a folder of the case; mount, umount, clear, sync, hades_system (which runs hades-confirm) and hades_seal_say are
# stand-ins: hades_system notes what it was given and what the boot partition held then, and answers as the case says.
# A case is one start (a run of the busybox sh), one or more questions in a row. The count is the decision hades-tries, in
# two copies (hades-verity of the tree, built for this machine); before 3.0, the file hades-confirm-wrong.
#   1  nothing counted yet: 3 attempts, counted on the boot partition before the question, which is writable for that
#      alone; a yes sets the count back (the file goes); what the program said is kept in the kernel log
#   2  wrong codes and no yes, three questions of one start: 3, then what is left of the 3 of the start, then none
#      ("start"), and the count is what was taken
#   3  9 counted: 1 attempt ("all" ends them), 10 after a wrong one; the next start none ("all"), only the power button,
#      and its yes sets the count back
#   4  a count that does not say a number of 0 to 10 (letters, 11, two lines, empty), in either form, or that is damaged
#      in both of its copies: none ("all"); in one, the other says it; 6 counted: 3 ("start"); 7 counted: 3, and "all",
#      since the two limits end together
#   5  the program says nothing of the attempts, or more than it had: all that it had stay taken
#   6  the boot partition cannot be made writable: none ("count"), nothing written
#   7  at an update (the boot partition in /flash, not yet in /sysroot); one that was writable already stays writable
#   8  the language of Kodi from its settings (in /sysroot/storage, or in /storage at an update); a value that is not a
#      language, settings that are a link, or none: en_gb
#   9  a yes after wrong codes: the count of the boot partition and the start's own back to 0
#  11  the count of a release before 3.0: read, and gone once the one of now says it, or at a yes
#  10  what the program is given: 60 seconds, the name of what is asked, and the release
#  13  (3.1) a question whose yes may be kept: only that one is given the box, and only a yes with its tick says so
#  12  (3.0) the question drawn too, where a screen can be drawn and the system has what draws it; the text of the console
#      alone in any other case. The language is what the functions of the screens say (functions, screen_lang)
# Then each mutation of the init (MUTATIONS) must fail a check: "mutation Mn caught", or "MUTATION Mn not caught". The
# last line: "confirm-init: N checks passed, M failed".
set -u
export LC_ALL=C
BB=${1:-} INIT=${2:-} W=${3:-} VERITY=${4:-} FUNCTIONS=${5:-}
[ -x "$BB" ] && [ -f "$INIT" ] && [ -x "$VERITY" ] && [ -f "$FUNCTIONS" ] ||
  { echo "usage: $0 <busybox> <init> <work folder> <hades-verity> <functions>"; exit 2; }
case "$W" in /*/*) ;; *) echo "FAIL 0 the work folder must be an absolute path: $W"; exit 1 ;; esac
PASS=0 FAILS=0 QUIET=0
ok() { PASS=$((PASS + 1)); [ $QUIET = 1 ] || echo "ok   $1"; }
fail() { FAILS=$((FAILS + 1)); [ $QUIET = 1 ] || echo "FAIL $1"; }
check() { if [ "$2" = "$3" ]; then ok "$1: $3"; else fail "$1: \"$3\" (must be \"$2\")"; fi; }
yes_if() { if eval "$2"; then ok "$1"; else fail "$1"; fi; }

rm -rf -- "$W"
mkdir -p "$W/bin" || exit 1
for a in $("$BB" --list); do ln -s "$BB" "$W/bin/$a"; done
cp "$VERITY" "$W/bin/hades-verity" || exit 1
R=$W/root
FN=$W/functions.sh
FNS="hades_confirm_flash hades_flash_open hades_decision_drop hades_confirm_wrong hades_confirm_count hades_confirm_count_old
  hades_confirm_lang hades_confirm"
SCREEN_FNS="screen_lang_chosen screen_lang"

# the functions of the init $1 and of the functions $2 into $FN, their absolute paths under $R; 1 when one is missing or
# a path is left
extract() {
  local fn
  {
    grep -E '^HADES_CONFIRM_(START|COUNT|COUNT_OLD)=' "$1"
    for fn in $FNS; do
      awk -v f="$fn" '$0 == f "() {" {on = 1} on {print} on && /^}$/ {exit}' "$1"
    done
    for fn in $SCREEN_FNS; do
      awk -v f="$fn" '$0 == f "() {" {on = 1} on {print} on && /^}$/ {exit}' "$2"
    done
  } | sed -e 's|/proc/mounts|$R/proc/mounts|g' -e 's|/sysroot/|$R/sysroot/|g' -e 's|echo /flash$|echo $R/flash|' \
          -e 's| /storage/| $R/storage/|g' -e 's|=/tmp/|=$R/tmp/|g' -e 's| /flash/EFI| $R/flash/EFI|g' \
          -e 's|"/sysroot\$SCREEN_KIT"|"$R/sysroot$SCREEN_KIT"|' > "$FN"
  for fn in $FNS $SCREEN_FNS; do
    grep -q "^$fn() {\$" "$FN" || return 1
  done
  ! grep -v '^ *#' "$FN" | sed 's|\$R/[^ "]*||g' | grep -E '/(proc|sysroot|flash|storage|tmp)([/ "]|$)' | grep -q .
}

# a case: the boot partition in /sysroot (after prepare_sysroot) or in /flash (at an update), read-only or writable,
# and the count it holds (none when not given)
setup() { # sysroot|flash ro|rw [<count> [before 3.0]]
  rm -rf -- "$R"
  mkdir -p "$R/proc" "$R/tmp" "$R/sysroot/flash" "$R/flash" "$R/sysroot/storage" "$R/storage"
  if [ "$1" = sysroot ]; then F=$R/sysroot/flash; else F=$R/flash; fi
  echo "/dev/sda1 $F vfat $2,relatime,fmask=0022 0 0" > "$R/proc/mounts"
  if [ $# = 3 ]; then printf '%b' "$3" | "$VERITY" put "$F" hades-tries
  elif [ $# = 4 ]; then printf '%b' "$3" > "$F/hades-confirm-wrong"; fi
}
answer() { # <n> <status> <lines that the program writes>...
  local n=$1 rc=$2
  shift 2
  echo "$rc" > "$R/rc.$n"
  printf '%s\n' "$@" > "$R/answer.$n"
}
start() { # <the calls of one start>
  rm -f "$R/args" "$R/seen" "$R/n" "$R/out"
  cat > "$R/run.sh" << EOF
R=$R
mount() {
  echo "mount \$*" >> \$R/mounts.log
  [ -e \$R/mount-fails ] && return 1
  case "\$1 \$2" in
    "-o remount,rw") sed -i "s| \$3 vfat ro,| \$3 vfat rw,|" \$R/proc/mounts ;;
    "-o remount,ro") sed -i "s| \$3 vfat rw,| \$3 vfat ro,|" \$R/proc/mounts ;;
  esac
  return 0
}
umount() { :; }
clear() { :; }
sync() { :; }
hades_seal_say() { echo "\$1" >> \$R/kmsg; }
SCREEN_KIT=/usr/share/hades-picture
screen_can() { [ -e \$R/can ]; }
hades_screen_ask() { echo ask >> \$R/screen; }
hades_screen_answered() { echo answered >> \$R/screen; }
hades_system() {
  local n
  echo "\$*" >> \$R/args
  n=\$(cat \$R/n 2>/dev/null || echo 0)
  n=\$((n + 1))
  echo \$n > \$R/n
  echo "\$(hades-verity get \$(hades_confirm_flash) hades-tries 2>/dev/null || echo none) \$(awk '{print substr(\$4, 1, 2)}' \$R/proc/mounts)" >> \$R/seen
  cat \$R/answer.\$n 2>/dev/null
  return \$(cat \$R/rc.\$n 2>/dev/null || echo 1)
}
. $FN
$1
echo "start=\$HADES_CONFIRM_START"
EOF
  ( cd "$R" && PATH=$W/bin "$W/bin/sh" "$R/run.sh" ) > "$R/out" 2>&1
}
count() { "$VERITY" get "$F" hades-tries 2>/dev/null || echo none; }
damage() { local d; d=$(head -c 40 "$F/$1"); echo "$d" > "$F/$1"; }
arg() { sed -n "${1}p" "$R/args" 2>/dev/null; }
seen() { sed -n "${1}p" "$R/seen" 2>/dev/null; }
out() { grep "^$1" "$R/out" | tail -n 1; }
mode() { awk '{print $4}' "$R/proc/mounts" | cut -c1-2; }

ALLOWED='hades-confirm: allowed with the code, typed on event2'
POWERED='hades-confirm: allowed with the power button of the computer (event0)'
NOTYET='hades-confirm: not allowed in 60 s'

checks() { # the checks, on the init $1 and the functions $2
  "$BB" sh -n "$1" > "$W/syntax.log" 2>&1 && ok "the whole init parses with the busybox sh" ||
    fail "the init does not parse: $(head -n 2 "$W/syntax.log")"
  extract "$1" "$2" || { fail "the functions, or their paths ($FN)"; return; }
  # 1
  setup sysroot ro; answer 1 0 'wrong 0' "$ALLOWED"; start 'hades_confirm once; echo "rc=$?"'
  check "1 asked with 3 attempts, the start's limit" "--tries 3 --locked start" "$(arg 1 | grep -o -- '--tries [0-9]* --locked [a-z]*')"
  check "1 the 3 counted before the question, the boot partition read-only again" "3 ro" "$(seen 1)"
  check "1 a yes: the count goes" none "$(count)"
  check "1 the status of the program" rc=0 "$(out rc=)"
  check "1 the boot partition read-only at the end" ro "$(mode)"
  check "1 written twice, writable for that alone" "4" "$(grep -c -e '-o remount,rw' -e '-o remount,ro' "$R/mounts.log")"
  check "1 what the program said, in the kernel log" "asked: once; $ALLOWED" "$(cat "$R/kmsg" 2>/dev/null)"
  # 2
  setup sysroot ro; answer 1 1 'wrong 2' "$NOTYET (2 wrong codes)"; answer 2 1 'wrong 1' "$NOTYET (1 wrong code)"
  answer 3 1 'wrong 0' "$NOTYET"
  start 'hades_confirm once; hades_confirm menu; hades_confirm always'
  check "2 the second question: what is left of the 3 of the start" "--tries 1 --locked start" "$(arg 2 | grep -o -- '--tries [0-9]* --locked [a-z]*')"
  check "2 the third: none, the start's limit" "--tries 0 --locked start" "$(arg 3 | grep -o -- '--tries [0-9]* --locked [a-z]*')"
  check "2 what the boot partition held at each question" "3 ro|3 ro|3 ro" "$(seen 1)|$(seen 2)|$(seen 3)"
  check "2 the count: what was taken" 3 "$(count)"
  check "2 the start's own count" start=3 "$(out start=)"
  # 3
  setup sysroot ro 9; answer 1 1 'wrong 1' "$NOTYET (1 wrong code)"; start 'hades_confirm once'
  check "3 9 counted: 1 attempt, \"all\" ends them" "--tries 1 --locked all" "$(arg 1 | grep -o -- '--tries [0-9]* --locked [a-z]*')"
  check "3 taken before the question" "10 ro" "$(seen 1)"
  check "3 the count" 10 "$(count)"
  rm -f "$R/mounts.log"; answer 1 0 'wrong 0' "$POWERED"; start 'hades_confirm once'
  check "3 the next start: none, \"all\"" "--tries 0 --locked all" "$(arg 1 | grep -o -- '--tries [0-9]* --locked [a-z]*')"
  check "3 the next start: nothing written before the question" "10 ro" "$(seen 1)"
  check "3 the yes of the power button sets the count back" none "$(count)"
  # 4
  for c in abc 11 '3\n4' '' ' 3' 03; do
    setup sysroot ro "$c"; answer 1 1 'wrong 0' "$NOTYET"; start 'hades_confirm once'
    check "4 a count of \"$c\": none" "--tries 0 --locked all" "$(arg 1 | grep -o -- '--tries [0-9]* --locked [a-z]*')"
    setup sysroot ro "$c" old; answer 1 1 'wrong 0' "$NOTYET"; start 'hades_confirm once'
    check "4 a count of \"$c\" of before 3.0: none" "--tries 0 --locked all" "$(arg 1 | grep -o -- '--tries [0-9]* --locked [a-z]*')"
  done
  setup sysroot ro 8; damage hades-tries; answer 1 1 'wrong 0' "$NOTYET"; start 'hades_confirm once'
  check "4 one copy damaged: the other says it" "--tries 2 --locked all" "$(arg 1 | grep -o -- '--tries [0-9]* --locked [a-z]*')"
  setup sysroot ro 8; damage hades-tries; damage hades-tries.2; answer 1 1 'wrong 0' "$NOTYET"; start 'hades_confirm once'
  check "4 both damaged: none" "--tries 0 --locked all" "$(arg 1 | grep -o -- '--tries [0-9]* --locked [a-z]*')"
  setup sysroot ro 6; answer 1 1 'wrong 0' "$NOTYET"; start 'hades_confirm once'
  check "4 a count of 6: 3 attempts, the start's limit" "--tries 3 --locked start" "$(arg 1 | grep -o -- '--tries [0-9]* --locked [a-z]*')"
  # (both limits end together: "all", since the next start has none either)
  setup sysroot ro 7; answer 1 1 'wrong 0' "$NOTYET"; start 'hades_confirm once'
  check "4 a count of 7: 3 attempts, then none until a yes" "--tries 3 --locked all" "$(arg 1 | grep -o -- '--tries [0-9]* --locked [a-z]*')"
  check "4 a count of 7, nothing taken: 7 again" 7 "$(count)"
  # 5
  setup sysroot ro; answer 1 1 'Traceback (most recent call last):'; start 'hades_confirm once'
  check "5 the program says nothing of the attempts: all 3 stay taken" 3 "$(count)"
  check "5 and the start's own count" start=3 "$(out start=)"
  setup sysroot ro 2; answer 1 1 'wrong 9' "$NOTYET"; start 'hades_confirm once'
  check "5 the program says more than it had: what it had" 5 "$(count)"
  # 6
  setup sysroot ro; : > "$R/mount-fails"; answer 1 0 'wrong 0' "$POWERED"; start 'hades_confirm once'
  check "6 a boot partition that cannot be written: none, \"count\"" "--tries 0 --locked count" "$(arg 1 | grep -o -- '--tries [0-9]* --locked [a-z]*')"
  check "6 nothing written" none "$(count)"
  # 7
  setup flash ro; answer 1 1 'wrong 1' "$NOTYET (1 wrong code)"; start 'hades_confirm any'
  check "7 at an update: counted in /flash, read-only again" "3 ro|1|ro" "$(seen 1)|$(count)|$(mode)"
  setup flash rw; answer 1 1 'wrong 1' "$NOTYET (1 wrong code)"; start 'hades_confirm any'
  check "7 a boot partition writable already: written, not remounted, writable still" "3 rw|1|rw|0" \
    "$(seen 1)|$(count)|$(mode)|$(grep -c remount "$R/mounts.log" 2>/dev/null)"
  # 8
  local g=.kodi/userdata/guisettings.xml
  for c in "sysroot es_es <setting id=\"locale.language\">resource.language.es_es</setting>" \
           "sysroot es_mx <setting id=\"locale.language\" default=\"true\">resource.language.es_mx</setting>" \
           "flash es_ar <setting id=\"locale.language\">resource.language.es_ar</setting>" \
           "sysroot en_gb <setting id=\"locale.language\">resource.language.../../x</setting>" \
           "sysroot en_gb <setting id=\"locale.language\">resource.language.a_b_c_d</setting>" \
           "sysroot en_gb <setting id=\"locale.language\">resource.language.es_es_mx</setting>" \
           "sysroot en_gb <setting id=\"locale.language\">resource.language.es_es;reboot</setting>" \
           "sysroot en_gb <setting id=\"locale.other\">resource.language.es_es</setting>"; do
    set -- $c
    setup $1 ro; answer 1 1 'wrong 0' "$NOTYET"
    if [ $1 = sysroot ]; then mkdir -p "$R/sysroot/storage/.kodi/userdata"; shift 2; echo "  $*" > "$R/sysroot/storage/$g"
    else mkdir -p "$R/storage/.kodi/userdata"; shift 2; echo "  $*" > "$R/storage/$g"; fi
    set -- $c
    start 'hades_confirm once'
    check "8 the language of \"$(echo "$c" | cut -d' ' -f3-)\" ($1)" "--lang $2" "$(arg 1 | grep -o -- '--lang [^ ]*')"
  done
  setup sysroot ro; answer 1 1 'wrong 0' "$NOTYET"; start 'hades_confirm once'
  check "8 no settings of Kodi: en_gb" "--lang en_gb" "$(arg 1 | grep -o -- '--lang [^ ]*')"
  setup sysroot ro; answer 1 1 'wrong 0' "$NOTYET"
  mkdir -p "$R/sysroot/storage/.kodi/userdata"
  echo '  <setting id="locale.language">resource.language.es_es</setting>' > "$R/es.xml"
  ln -s "$R/es.xml" "$R/sysroot/storage/$g"
  start 'hades_confirm once'
  check "8 settings of Kodi that are a link: not read, en_gb" "--lang en_gb" "$(arg 1 | grep -o -- '--lang [^ ]*')"
  # 13
  kept() { start "hades_confirm $1"'; echo "rc=$? keep=$HADES_CONFIRM_KEEP"'; echo "$(arg 1 | grep -c -- '--keep yes') $(out rc=)"; }
  setup sysroot ro; answer 1 0 'wrong 0' keep "$ALLOWED, and not to be asked again on this drive"
  check "13 a question that may be kept, ticked: the program is told so, and the init knows" "1 rc=0 keep=yes" "$(kept 'internal "" "" yes')"
  check "13 a question that may not: neither" "0 rc=0 keep=" "$(kept once)"
  setup sysroot ro; answer 1 0 'wrong 0' "$ALLOWED"
  check "13 not ticked" "1 rc=0 keep=" "$(kept 'internal "" "" yes')"
  setup sysroot ro; answer 1 1 'wrong 0' keep "$NOTYET"
  check "13 a no is never kept" "1 rc=1 keep=" "$(kept 'internal "" "" yes')"
  setup sysroot ro; answer 1 0 'wrong 0' keep "$ALLOWED"; answer 2 0 'wrong 0' "$POWERED"
  start 'hades_confirm internal "" "" yes; hades_confirm once; echo "rc=$? keep=$HADES_CONFIRM_KEEP"'
  check "13 the next question starts without it" "rc=0 keep=" "$(out rc=)"
  # 9
  setup sysroot ro 5; answer 1 1 'wrong 2' "$NOTYET (2 wrong codes)"; answer 2 0 'wrong 0' "$ALLOWED"
  answer 3 1 'wrong 0' "$NOTYET"
  start 'hades_confirm once; hades_confirm menu; hades_confirm always'
  check "9 a yes after wrong codes: the next question has 3 again" "--tries 1 --locked start|--tries 3 --locked start" \
    "$(arg 2 | grep -o -- '--tries [0-9]* --locked [a-z]*')|$(arg 3 | grep -o -- '--tries [0-9]* --locked [a-z]*')"
  check "9 the count after the third question" none "$(count)"
  check "9 the start's own count" start=0 "$(out start=)"
  # 11
  setup sysroot ro 8 old; answer 1 1 'wrong 1' "$NOTYET (1 wrong code)"; answer 2 0 'wrong 0' "$POWERED"; start 'hades_confirm once'
  check "11 what a release before 3.0 counted" "--tries 2 --locked all|10 ro" "$(arg 1 | grep -o -- '--tries [0-9]* --locked [a-z]*')|$(seen 1)"
  check "11 kept as one of now, the file of before gone" "9 none" "$(count) $([ -e "$F/hades-confirm-wrong" ] && echo there || echo none)"
  setup sysroot ro 8 old; answer 1 0 'wrong 0' "$ALLOWED"; start 'hades_confirm once'
  check "11 a yes: no count of either" "none none" "$(count) $([ -e "$F/hades-confirm-wrong" ] && echo there || echo none)"
  # 10
  setup sysroot ro; answer 1 1 'wrong 0' "$NOTYET"; start 'hades_confirm older "LibreELEC-Hades-2.0.1.tar"'
  check "10 what the program is given" "/usr/bin/python3 -I /usr/lib/libreelec/hades-confirm 60 --what older --detail LibreELEC-Hades-2.0.1.tar --facts  --lang en_gb --tries 3 --locked start" "$(arg 1)"
  check "10 the kernel log" "asked: older (LibreELEC-Hades-2.0.1.tar); $NOTYET" "$(cat "$R/kmsg")"
  setup sysroot ro; answer 1 1 'wrong 0' "$NOTYET"; start 'hades_confirm othersb "Another build" 34679,34681'
  check "10 what the person should know besides" "--detail Another build --facts 34679,34681 --lang en_gb" "$(arg 1 | grep -o -- '--detail .* --lang [^ ]*')"
  # 12
  drawn() { # <what there is: kit, module, can>...: whether the program is told to draw
    setup sysroot ro; answer 1 0 'wrong 0' "$ALLOWED"
    local x
    for x; do
      case $x in
        kit) mkdir -p "$R/sysroot/usr/share/hades-picture" ;;
        module) mkdir -p "$R/sysroot/usr/lib/libreelec"; : > "$R/sysroot/usr/lib/libreelec/hades_screen.py" ;;
        can) : > "$R/can" ;;
      esac
    done
    start 'hades_confirm once'
    echo "$(arg 1 | grep -o -- '--locked .*') $(tr '\n' ' ' < "$R/screen")"
  }
  check "12 the question drawn too, the screen of before put aside and what follows told" "--locked start --drawn yes ask answered " "$(drawn kit module can)"
  check "12 no screen can be drawn: the console alone" "--locked start ask answered " "$(drawn kit module)"
  check "12 a system without what is drawn with" "--locked start ask answered " "$(drawn module can)"
  check "12 a system without the program that draws it" "--locked start ask answered " "$(drawn kit can)"
}

echo "== the init"
checks "$INIT" "$FUNCTIONS"
TOTAL_PASS=$PASS TOTAL_FAILS=$FAILS
# mutations: <name>|<sed program on the init, or on the functions for a name with an L>
QUIET=1
while IFS='|' read -r m prog; do
  [ -n "$m" ] || continue
  cp "$INIT" "$W/init.$m"
  cp "$FUNCTIONS" "$W/functions.$m"
  case $m in
    L*) sed -e "$prog" "$FUNCTIONS" > "$W/functions.$m" ;;
    *) sed -e "$prog" "$INIT" > "$W/init.$m" ;;
  esac
  if cmp -s "$W/init.$m" "$INIT" && cmp -s "$W/functions.$m" "$FUNCTIONS"; then
    echo "MUTATION $m (its text is no longer in the script) not caught"; TOTAL_FAILS=$((TOTAL_FAILS + 1)); continue
  fi
  PASS=0 FAILS=0
  checks "$W/init.$m" "$W/functions.$m" > "$W/mut.log" 2>&1
  if [ $FAILS -gt 0 ]; then
    echo "mutation $m caught ($FAILS checks)"
  else
    echo "MUTATION $m ($prog) not caught"; TOTAL_FAILS=$((TOTAL_FAILS + 1))
  fi
done << 'MUT'
M1|s/^  if \[ \$tries -gt 0 \] \&\& ! hades_confirm_count \$((total + tries)); then$/  if false; then/
M2|s/^    \*) echo 10 ;;$/    *) echo 0 ;;/
M3|s/^    hades_confirm_count 0 || hades_seal_say/    : || hades_seal_say/
M4|s/^    HADES_CONFIRM_START=\$((HADES_CONFIRM_START + wrong))$/    :/
M5|s/^  if \[ \$((10 - total)) -le \$tries \]; then$/  if false; then/
M6|s/^    tries=0$/    :/
M8|s/^    \*) wrong=\$tries ;;$/    *) wrong=0 ;;/
M9|s/^    \[0-9\]) \[ "\$wrong" -le \$tries \] || wrong=\$tries ;;$/    [0-9]) ;;/
M10|s/^  \[ -z "\$ro" \] || mount -o remount,ro "\$d"$/  :/
M11|s/^    HADES_CONFIRM_START=0$/    :/
M12|s/hades-confirm 60 --what/hades-confirm 30 --what/
M13|s/^  if \[ \$((10 - total)) -le \$tries \]; then$/  if [ $((10 - total)) -lt $tries ]; then/
M14|s/^    n=\$(dd if="\$f" bs=8 count=1 2>\/dev\/null)$/    n=$(head -c 8 "$f" 2>\/dev\/null)/
M16|s/^    n=\$(hades-verity get "\$d" \$HADES_CONFIRM_COUNT) || n=""$/    n=$(hades-verity get "$d" $HADES_CONFIRM_COUNT) || n=0/
M17|s/^  hades_flash_open rm -f "\$f"$/  :/
M18|s/ \&\& \[ -d "\/sysroot\$SCREEN_KIT" \]//
M19|s/^    drawn=" --drawn yes"$/    :/
M20|s/^  if screen_can \&\& /  if /
L1|s/^    \*\[!a-z_@\]\* | .*) ;;$/    not-a-language) ;;/
L2|s/^    if \[ -f "\$f" \] \&\& \[ ! -L "\$f" \]; then$/    if [ -f "$f" ]; then/
MUT
echo "confirm-init: $TOTAL_PASS checks passed, $TOTAL_FAILS failed"
[ $TOTAL_FAILS = 0 ]
