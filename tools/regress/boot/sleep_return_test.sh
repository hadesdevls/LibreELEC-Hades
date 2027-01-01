#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Host test of sleep-return.sh (packages/sysutils/hades-wake/scripts): the mark of each sleep, the start that finds one,
# the sleep without the driver of USB4 on a PC that hung with it, and what the settings read. A /sys of files stands for
# the PCs, and the busybox of a system runs it.
#
# Usage: sleep_return_test.sh <busybox> <sleep-return.sh>
# Then each of its mutations (a copy of the script with one rule changed) must fail a check: "mutation Mn (...) caught".
# Exit 0 when every check passes and every mutation is caught, 1 otherwise, 2 when the test could not run.
set -u
BBI=$(readlink -f "${1:-}"); SC=$(readlink -f "${2:-}")
[ -x "$BBI" ] && [ -f "$SC" ] || { echo "usage: $0 <busybox> <sleep-return.sh>"; exit 2; }
T=$(mktemp -d) || exit 2
trap 'rm -rf -- "${T:?}"' EXIT
mkdir -p "$T/bb"
for a in $("$BBI" --list); do ln -s "$BBI" "$T/bb/$a"; done
rm -f "${T:?}/bb/modprobe" "${T:?}/bb/dmesg"
cat > "$T/bb/modprobe" <<X
#!$T/bb/sh
echo "\$*" >> $T/asked
[ ! -f $T/stays ] || exit 1
case "\$*" in "-r thunderbolt") mv $T/pc/bus/pci/devices/usb4/driver $T/pc/unbound ;; thunderbolt) mv $T/pc/unbound $T/pc/bus/pci/devices/usb4/driver ;; esac
X
printf '#!%s/bb/sh\ncat %s/dmesg\n' "$T" "$T" > "$T/bb/dmesg"
chmod +x "$T/bb/modprobe" "$T/bb/dmesg"
FAILS=0 CHECKS=0
check() {
  CHECKS=$((CHECKS + 1))
  if [ "$2" = "$3" ]; then echo "  ok   $1"; else echo "  FAIL $1"; echo "       got:  $2"; echo "       want: $3"; FAILS=$((FAILS + 1)); fi
}
run() {
  env -i PATH="$T/bb" LC_ALL=C HADES_SYSFS="$T/pc" HADES_RUN="$T/ran" HADES_KMSG="$T/kmsg" HADES_SLEEPS="$T/sleeps" \
    HADES_BOOT_ID="$T/boot_id" "$T/bb/sh" "$S" "$@"
}
w() { mkdir -p "$(dirname "$1")"; printf '%s\n' "$2" > "$1"; }
pci() { w "$T/pc/bus/pci/devices/$1/vendor" "$2"; w "$T/pc/bus/pci/devices/$1/class" "$3"; [ -z "${4:-}" ] || ln -sfn "../../drivers/$4" "$T/pc/bus/pci/devices/$1/driver"; }
# a new PC: a mini PC with a USB4 controller of AMD, its driver bound, and nothing connected through it
fresh() {
  rm -rf "${T:?}/pc" "${T:?}/ran" "${T:?}/sleeps" "${T:?}/stays"
  mkdir -p "$T/ran" "$T/pc/bus/thunderbolt/devices/domain0" "$T/pc/bus/thunderbolt/devices/0-0" "$T/pc/bus/thunderbolt/devices/0-0:1.1"
  : > "$T/dmesg"; : > "$T/kmsg"; : > "$T/asked"
  board Topton "D12 Ultra"
  pci usb4 0x1022 0x0c0340 thunderbolt
  pci xhci 0x1022 0x0c0330 xhci_hcd
  echo boot-1 > "$T/boot_id"; n=1
}
board() { w "$T/pc/class/dmi/id/board_vendor" "$1"; w "$T/pc/class/dmi/id/board_name" "$2"; w "$T/pc/class/dmi/id/product_name" "$2"; }
# the PC sleeps and comes back; or it is started again without coming back, with what the kernel says of that
sleeps() { run pre suspend; run post suspend; }
hangs() { run pre suspend; again "${1:-}"; }
BUTTON="power button was pressed for 4 seconds"
again() {
  n=$((n + 1)); echo "boot-$n" > "$T/boot_id"; rm -rf "${T:?}/ran"; mkdir -p "$T/ran"
  [ ! -L "$T/pc/unbound" ] || mv "$T/pc/unbound" "$T/pc/bus/pci/devices/usb4/driver"
  { echo "Linux version"; [ -z "${1:-}" ] || echo "x86/amd: Previous system reset reason [0x00080002]: $1"; } > "$T/dmesg"
  run start
}
# "<what the settings read, without what is empty>"
says() { run state | sed -n -e '/^pc /d' -e '/ $/d' -e p | tr '\n' ' ' | sed 's/ $//'; }
some() { run state | awk -v k=" $* " 'index(k, " " $1 " ") { printf "%s%s %s", (n++ ? " " : ""), $1, $2 }'; }
marks() { ls "$T/sleeps" 2>/dev/null | grep -c asleep; }

all() {
  fresh
  check "a PC that never slept: nothing is known, and nothing is written" "$(says)/$(ls "$T/sleeps" 2>/dev/null)" "controller bound returned 0 lost 0 row 0 usb4 with out 0/"
  check "its name is that of its board" "$(run state | head -n 1)" "pc Topton D12 Ultra D12 Ultra"
  sleeps; sleeps
  check "two sleeps that it came back from" "$(some returned lost row out)" "returned 2 lost 0 row 0 out 0"
  check "with the driver, which nobody touched, and no mark left" "$(cat "$T/asked")/$(marks)" "/0"
  again
  check "a start after them: nothing to say" "$(some returned lost)/$(cat "$T/kmsg")" "returned 2 lost 0/"

  run pre suspend
  check "while it sleeps there is a mark" "$(cut -d' ' -f1,3,5 "$T/sleeps/asleep")" "asleep-1 boot-2 bound"
  run start
  check "which this start itself does not take for another one" "$(some lost)/$(marks)" "lost 0/1"
  run post suspend

  hangs "$BUTTON"
  check "the power button had to be held: counted, and from now on without the driver" "$(some returned lost row usb4 by news)" \
    "returned 3 lost 1 row 1 usb4 without by hades news usb4"
  check "said in the kernel log" "$(grep -c 'did not come back from the sleep of 20.*(1 in a row, 1 of 4 in all; its buttons had to be used)' "$T/kmsg") $(grep -c 'sleeps without the driver of USB4' "$T/kmsg")" "1 1"
  run told
  check "said on the screen once" "$(some news usb4)" "usb4 without news "
  : > "$T/asked"
  sleeps
  check "the driver goes before the sleep and comes back after it" "$(tr '\n' '|' < "$T/asked")$(some returned row out)" "-r thunderbolt|thunderbolt|returned 4 row 0 out 1"
  mkdir "$T/pc/bus/thunderbolt/devices/0-1"; : > "$T/asked"
  sleeps
  check "with something connected through USB4 it stays" "$(cat "$T/asked")$(some returned out controller)" "controller plugged returned 5 out 1"
  rmdir "$T/pc/bus/thunderbolt/devices/0-1"; mkdir "$T/pc/bus/thunderbolt/devices/0-0:1.2"
  sleeps
  check "a retimer of the port itself is nothing connected" "$(some out controller)" "controller bound out 2"
  : > "$T/stays"; : > "$T/asked"
  sleeps
  check "a driver that does not go: the sleep goes on, and nothing is put back" "$(cat "$T/asked")/$(some returned out)/$(grep -c 'could not be taken away' "$T/kmsg")" "-r thunderbolt/returned 7 out 2/1"
  mv "$T/stays" "$T/stayed"

  hangs "$BUTTON"
  check "it hung without the driver too: the driver was not it, and turning the PC off is proposed" "$(some usb4 by helped news row)" "row 1 usb4 with by  helped no news off"
  run told
  hangs "$BUTTON"
  check "it is not taken away again" "$(some usb4 helped)" "usb4 with helped no"
  run told; hangs "$BUTTON"
  check "nor is it said at each start" "$(some row news)" "row 3 news "
  sleeps; hangs "$BUTTON"
  check "once it came back in between, it is" "$(some row news)" "row 1 news off"

  fresh; hangs ""
  check "nothing says that somebody had to use its buttons: the power may have been cut: counted, and nothing is changed" "$(some lost row usb4 news)/$(cat "$T/asked")" "lost 1 row 1 usb4 with news /"
  hangs "ACPI power state transition occurred"
  check "twice in a row, whatever the reason: without the driver" "$(some lost row usb4 news)" "lost 2 row 2 usb4 without news usb4"
  fresh; hangs ""; sleeps; hangs ""
  check "twice, and not in a row: nothing" "$(some lost row usb4 news)" "lost 2 row 1 usb4 with news "
  fresh; hangs "system reset pin BP_SYS_RST_L was tripped"
  check "the reset button counts as the power button" "$(some usb4)" "usb4 without"

  fresh; run usb4 with; hangs "$BUTTON"
  check "the person wants the driver: it stays, and turning the PC off is proposed" "$(some usb4 by news)" "usb4 with by person news off"
  fresh; run usb4 without; sleeps
  check "the person does not want it: without it, before any hang" "$(tr '\n' '|' < "$T/asked")$(some usb4 by out)" "-r thunderbolt|thunderbolt|usb4 without by person out 1"
  hangs "$BUTTON"
  check "and it is the person who puts it back" "$(some usb4 by news)" "usb4 without by person news off"
  check "another word is none" "$(run usb4 maybe; echo $?)/$(some usb4)" "2/usb4 without"
  run usb4 auto; hangs "$BUTTON"
  check "by itself again: as on a PC where nobody chose" "$(some usb4 by news)" "usb4 without by hades news usb4"

  fresh; pci usb4 0x8086 0x0c0340 thunderbolt; hangs "$BUTTON"
  check "a USB4 controller of another maker: its driver is not touched" "$(some controller usb4 news)" "controller none usb4 with news off"
  fresh; mv "$T/pc/bus/pci/devices/usb4" "$T/pc/none"; run pre suspend; echo boot-9 > "$T/boot_id"; echo "x86/amd: Previous system reset reason [0x00000002]: $BUTTON" > "$T/dmesg"; run start; sleeps
  check "a PC without USB4: only said" "$(some controller usb4 news)/$(cat "$T/asked")" "controller none usb4 with news off/"
  fresh; mkdir "$T/pc/bus/thunderbolt/devices/0-1"; hangs "$BUTTON"
  check "it hung with something connected through USB4: the driver stays" "$(some usb4 news)" "usb4 with news off"

  fresh; run pre suspend; board ASUS "X670E"; again "$BUTTON"
  check "the drive went to another PC while the first one slept: nothing is counted" "$(some returned lost usb4)/$(ls "$T/sleeps" | wc -l)" "returned 0 lost 0 usb4 with/0"
  hangs "$BUTTON"; board Topton "D12 Ultra"
  check "what a PC does is its own" "$(some lost usb4)" "lost 0 usb4 with"

  fresh; hangs "$BUTTON"
  f=$(ls "$T"/sleeps/????????????)
  printf 'returned 7\nlost $(id)\nusb4 none\nby hades; id\nnews usb4\nother 1\nrow 999999999999999999\n' > "$f"
  check "a file with other words in it: only what it may say" "$(says)" "controller bound returned 7 lost 0 row 0 usb4 with out 0 news usb4"
  echo "returned 5" > "$T/elsewhere"; ln -sfn "$T/elsewhere" "$f"
  check "nor through a link" "$(some returned)" "returned 0"
  sleeps
  check "which is not written through either" "$(cat "$T/elsewhere")/$(some returned)" "returned 5/returned 1"
  for bad in "" "asleep-1" "asleep-1 xyz boot-0 1 bound" "asleep-2 0123456789ab boot-0 1 bound" "asleep-1 ../../etc/pa boot-0 1 bound"; do
    echo "$bad" > "$T/sleeps/asleep"; run start
  done
  check "a mark that is not one goes, and counts nothing" "$(some lost)/$(marks)" "lost 0/0"
  run >/dev/null 2>&1; check "no word: how it is used" "$?" 2
}
S=$SC
all
if [ "$FAILS" = 0 ]; then
  C=$CHECKS
  while IFS='|' read -r m what x; do
    S=$T/mut.sh
    sed -e "$x" "$SC" > "$S"
    if cmp -s "$S" "$SC"; then echo "mutation $m ($what): its text is no longer there"; FAILS=$((FAILS + 1)); continue; fi
    got=$(all 2>/dev/null | grep -m 1 '^  FAIL')
    if [ -n "$got" ]; then echo "mutation $m ($what) caught:${got#  FAIL}"; else echo "mutation $m ($what) not caught"; FAILS=$((FAILS + 1)); fi
  done <<'MUT'
M1|any loss of a sleep changes the PC|s/^  if \[ -n "${stuck}" \] .*; then$/  if true; then/
M2|the reason of the reset is not looked at|s/^  was_stuck && stuck=yes$/  :/
M3|what is connected through USB4 loses its driver|s/^      \*) p=plugged ;;$/      *) ;;/
M4|a controller of any maker|s/ && \[ "$(one "${d}\/vendor")" = 0x1022 \]//
M5|the choice of the person is changed|s/ && \[ "${by}" != person \]//
M6|tried again and again|s/ && \[ -z "${helped}" \]//
M7|it stays without the driver that was not it|s/^        usb4=with by="" helped=no$/        helped=no/
M8|the driver does not come back|s/^    "${MODPROBE}" thunderbolt .*$/    :/
M9|this start takes itself for another one|s/^  \[ "${boot}" != "$(one "${BOOT_ID}")" .*$/  :/
M10|the sleep of another PC|s/^  if \[ "${key}" != "$(pc_key)" \]; then$/  if false; then/
M11|said at each start|s/^      \[ "${row}" -gt 2 \] .*$/      news=off/
M12|a sleep that it came back from does not end the row|s/^  returned=$((returned + 1)) row=0$/  returned=$((returned + 1))/
M13|the words of the file are taken as they are|s/^        case "${v}" in \*\[!0-9\]\*.*$/        eval "${k}=${v}" ;;/
MUT
  CHECKS=$C
fi
[ "$FAILS" = 0 ] && echo "SLEEP RETURN PASSED: $CHECKS checks" || echo "SLEEP RETURN FAILED: $FAILS"
[ "$FAILS" = 0 ]
