#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Host test of sleep-return.sh (packages/sysutils/hades-wake/scripts): the mark of each sleep, the start that finds one,
# the sleep without the driver of USB4 on a PC that hung with it, and what the settings read. And the PC that turns itself
# on again: the mark of each time it is turned off or restarts, and the start after it. A /sys of files stands for the
# PCs, and the busybox of a system runs it.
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
rm -f "${T:?}/bb/modprobe" "${T:?}/bb/dmesg" "${T:?}/bb/systemctl"
cat > "$T/bb/modprobe" <<X
#!$T/bb/sh
echo "\$*" >> $T/asked
[ ! -f $T/stays ] || exit 1
case "\$*" in "-r thunderbolt") mv $T/pc/bus/pci/devices/usb4/driver $T/pc/unbound ;; thunderbolt) mv $T/pc/unbound $T/pc/bus/pci/devices/usb4/driver ;; esac
X
printf '#!%s/bb/sh\ncat %s/dmesg\n' "$T" "$T" > "$T/bb/dmesg"
printf '#!%s/bb/sh\n[ ! -f %s/deaf ] || exec sleep 30\ncat %s/jobs\n' "$T" "$T" "$T" > "$T/bb/systemctl"
chmod +x "$T/bb/modprobe" "$T/bb/dmesg" "$T/bb/systemctl"
FAILS=0 CHECKS=0
check() {
  CHECKS=$((CHECKS + 1))
  if [ "$2" = "$3" ]; then echo "  ok   $1"; else echo "  FAIL $1"; echo "       got:  $2"; echo "       want: $3"; FAILS=$((FAILS + 1)); fi
}
run() {
  env -i PATH="$T/bb" LC_ALL=C HADES_SYSFS="$T/pc" HADES_RUN="$T/ran" HADES_KMSG="$T/kmsg" HADES_SLEEPS="$T/sleeps" \
    HADES_BOOT_ID="$T/boot_id" HADES_UPTIME="$T/uptime" HADES_RELEASE="$T/release" "$T/bb/sh" "$S" "$@"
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
  w "$T/pc/class/rtc/rtc0/since_epoch" 1800000000; : > "$T/pc/class/rtc/rtc0/wakealarm"
  echo "7.31 20.02" > "$T/uptime"; echo "Generic.x86_64-3.1.1" > "$T/release"
}
# leaves <poweroff|reboot> <seconds>: the PC is turned off or restarts, and its kernel starts again so much later
leaves() {
  echo "  12 $1.target  start  waiting" > "$T/jobs"; run off; comes_up "$2"
}
comes_up() {
  w "$T/pc/class/rtc/rtc0/since_epoch" $(($(cat "$T/pc/class/rtc/rtc0/since_epoch") + $1 + 7)); again "ACPI power state transition occurred"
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

  # ---- a PC that turns itself on again
  fresh; sleeps; leaves poweroff 9
  check "how long this PC takes to restart is not known yet: nothing is concluded" "$(some on onrow restart usb4)" "usb4 with restart  on  onrow "
  leaves reboot 21; leaves reboot 34; leaves reboot 18; leaves reboot 25
  check "its shortest restart is what it takes with nobody at it" "$(some restart)" "restart 18"
  echo "  12 reboot.target  start  waiting" > "$T/jobs"; run off; echo "Generic.x86_64-3.1.2" > "$T/release"; comes_up 15
  check "not one on the way of an update" "$(some restart)" "restart 18"
  fresh; leaves reboot 400
  check "nor one with another system in between" "$(some restart)" "restart "

  fresh; leaves reboot 18; : > "$T/kmsg"; sleeps; leaves poweroff 90
  check "turned off after a sleep, and on the next time somebody wanted it: nothing" "$(some on onrow usb4 news)/$(cat "$T/kmsg")" "usb4 with news  on  onrow /"
  sleeps; leaves poweroff 20
  check "on again at once, with nobody at it: without the driver from now on" "$(some on usb4 by why news)" "usb4 without by hades why on news on on 1"
  check "said in the kernel log" "$(grep -c 'was on again 20 s after it was turned off (a restart of it takes 18 s), and it had slept before (the driver of USB4 during the sleep: bound; 1 in a row, 1 in all)' "$T/kmsg") $(grep -c 'sleeps without the driver of USB4' "$T/kmsg")" "1 1"
  run told; : > "$T/asked"; sleeps; leaves poweroff 300
  check "it sleeps without it, and stays off" "$(tr '\n' '|' < "$T/asked")$(some usb4 out on news)" "-r thunderbolt|thunderbolt|usb4 without out 1 news  on 1"
  hangs "$BUTTON"
  check "a sleep that it hangs in says nothing of that" "$(some usb4 by why news)" "usb4 without by hades why on news off"
  run told; sleeps; leaves poweroff 20
  check "on again without the driver too: the driver was not it" "$(some usb4 by why helped)/$(grep -c 'without the driver of USB4 (thunderbolt) too: the driver stays' "$T/kmsg")" "usb4 with by  why  helped no/1"
  sleeps; leaves poweroff 20; sleeps; leaves poweroff 20
  check "it is not taken away again" "$(some usb4 on)" "usb4 with on 4"

  fresh; leaves reboot 18; sleeps; leaves poweroff 30
  check "a little later, as somebody who pressed the button: counted, and nothing is changed" "$(some on onrow usb4 news)" "usb4 with news  on 1 onrow 1"
  sleeps; leaves poweroff 500; sleeps; leaves poweroff 33
  check "again, with one that it stayed off in between: nothing" "$(some on onrow usb4)" "usb4 with on 2 onrow 1"
  sleeps; leaves poweroff 33
  check "twice in a row: without the driver" "$(some on usb4 by why news)" "usb4 without by hades why on news on on 3"
  run usb4 auto
  check "by itself again, in the settings: as on a PC where nothing was seen" "$(says)" "controller bound returned 4 lost 0 row 0 usb4 with out 0 restart 18"

  fresh; leaves reboot 18; : > "$T/kmsg"; leaves poweroff 19
  check "without having slept it is something else: said in the log, and nothing is changed" "$(some on plain usb4 news)/$(grep -c 'had not slept: a button, a receiver' "$T/kmsg")" "usb4 with news  on  plain 1/1"
  sleeps; leaves poweroff 19
  check "nor after a sleep, as it does it without one too" "$(some on usb4)" "usb4 with on 1"
  sleeps; leaves poweroff 19
  check "until it does it more often after one" "$(some on plain usb4 why)" "usb4 without why on on 2 plain 1"

  fresh; leaves reboot 18; run usb4 with; sleeps; leaves poweroff 19; sleeps; leaves poweroff 19
  check "the person wants the driver: it stays" "$(some usb4 by on news)" "usb4 with by person news  on 2"
  fresh; pci usb4 0x8086 0x0c0340 thunderbolt; leaves reboot 18; sleeps; leaves poweroff 19; sleeps; leaves poweroff 19
  check "a USB4 controller of another maker: counted, its driver is not touched" "$(some controller usb4 on)" "controller none usb4 with on 2"
  fresh; leaves reboot 18; mkdir "$T/pc/bus/thunderbolt/devices/0-1"; sleeps; leaves poweroff 19
  check "with something connected through USB4 all along: counted, and no more" "$(some usb4 on)" "usb4 with on 1"
  rmdir "$T/pc/bus/thunderbolt/devices/0-1"; sleeps; mkdir "$T/pc/bus/thunderbolt/devices/0-1"; sleeps; rmdir "$T/pc/bus/thunderbolt/devices/0-1"; leaves poweroff 19
  check "one sleep with the driver and nothing connected is enough" "$(some usb4 why on)" "usb4 without why on on 2"

  fresh; leaves reboot 18; sleeps; echo 1800009999 > "$T/pc/class/rtc/rtc0/wakealarm"; leaves poweroff 19
  check "one that was to turn itself on, for a recording" "$(some on usb4)/$(ls "$T/sleeps" | grep -c off)" "usb4 with on /0"
  fresh; leaves reboot 18; sleeps; : > "$T/deaf"; at=$(date +%s); echo "  12 poweroff.target  start  waiting" > "$T/jobs"; run off; at=$(($(date +%s) - at)); rm "$T/deaf"
  check "systemd does not say what it does: no mark, and nobody waits" "$(ls "$T/sleeps" | grep -c off)/$([ "$at" -le 4 ] && echo soon)" "0/soon"
  echo "  12 halt.target  start  waiting" > "$T/jobs"; run off
  check "neither turned off nor a restart: no mark" "$(ls "$T/sleeps" | grep -c off)" 0
  fresh; leaves reboot 18; sleeps; echo "  12 poweroff.target  start  waiting" > "$T/jobs"; run off
  check "the mark: the PC, the start, its clock, what it does, the sleep and the build" "$(cut -d' ' -f1,3- "$T/sleeps/off")" "off-1 boot-2 1800000025 poweroff bound Generic.x86_64-3.1.1"
  run start
  check "which this start itself does not take for another one" "$(some on)/$(ls "$T/sleeps" | grep -c off)" "on /1"
  board ASUS "X670E"; comes_up 19
  check "the drive went to another PC meanwhile: nothing is counted" "$(some on usb4)/$(ls "$T/sleeps" | grep -c off)" "usb4 with on /0"
  board Topton "D12 Ultra"; sleeps; echo "  12 poweroff.target  start  waiting" > "$T/jobs"; run off; comes_up -60
  check "a clock that was set back in between: nothing" "$(some on usb4)" "usb4 with on "
  echo "off-1 $(ls "$T"/sleeps | grep -x '............') boot-0 1800000000 poweroff bound x" > "$T/elsewhere"; ln -sfn "$T/elsewhere" "$T/sleeps/off"; w "$T/pc/class/rtc/rtc0/since_epoch" 1800000026; run start
  check "a mark that is a link is not read, and goes" "$(some on)/$([ -L "$T/sleeps/off" ] && echo link)/$(cut -d' ' -f1 "$T/elsewhere")" "on //off-1"
  for bad in "" "off-1" "off-1 KEY boot-0 x poweroff bound x" "off-2 KEY boot-0 1800000000 poweroff bound x" "off-1 ../../etc/pa boot-0 1800000000 poweroff bound x" "off-1 KEY boot-0 1800000000 \$(id) bound x"; do
    echo "$bad" | sed "s/KEY/$(ls "$T"/sleeps | grep -x '............')/" > "$T/sleeps/off"; run start
  done
  check "one that is none goes, and counts nothing" "$(some on usb4)/$(ls "$T/sleeps" | grep -c off)" "usb4 with on /0"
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
M14|any restart is the shortest|s/ && \[ "${gap}" -lt "${restart:-999}" \]//
M15|an update is a restart as any other|s/^    if \[ "${made}" = "$(build)" \] \&\& /    if /
M16|another system in between|s/^ALONE=2 SOON=15 RESTART=90$/ALONE=2 SOON=15 RESTART=900/
M17|whenever it is turned on again|s/^ALONE=2 SOON=15 /ALONE=2 SOON=1500 /
M18|somebody who pressed the button is nobody|s/^ALONE=2 SOON=15 /ALONE=15 SOON=15 /
M19|the time since the start of the kernel is not taken off|s/^  gap=$((now - up - clock))$/  gap=$((now - clock))/
M20|one that stayed off does not end the row|s/ || { onrow=""; write_pc; }$/ || :/
M21|one without a sleep is held against the driver|s/^  if \[ "${slept}" = no \]; then$/  if false; then/
M22|nor does it matter how often|s/^       \[ "${on}" -gt "${plain:-0}" \]; then$/       true; then/
M23|against the person|s/^    if \[ "${slept}" = bound \] \&\& \[ "${usb4}" = with \] \&\& \[ "${by}" != person \] \&\&/    if [ "${slept}" = bound ] \&\& [ "${usb4}" = with ] \&\&/
M24|whatever it slept with|s/^    if \[ "${slept}" = bound \] \&\& \[ "${usb4}" = with \]/    if [ "${usb4}" = with ]/
M25|it stays without the driver that was not it either|s/^      usb4=with by="" why="" helped=no onrow=""$/      onrow=""/
M26|a recording that is to come|s/^    poweroff) \[ -z .*$/    poweroff) ;;/
M27|it waits for systemd|s/^  (sleep 2; kill ${asked}) /  (sleep 9; kill ${asked}) /
M28|a hang says that it turned itself on for nothing|s/ && \[ "${why}" != on \]; then$/; then/
M29|the last sleep alone counts|s/^    bound:\* | plugged: .*$/    *) echo "${how}" > "${SLEPT}" ;;/
M30|the mark is read by the start that left it|s/^  \[ "${boot}" != "$(one "${BOOT_ID}")" \] || return 0$/  :/
M31|the mark of another PC|s/^  \[ "${w}" = off-1 \] \&\& \[ "${key}" = "$(pc_key)" \] || return 0$/  :/
M32|through a link|s/^  \[ -f "${OFF}" \] \&\& \[ ! -L "${OFF}" \] .*$/  [ -f "${OFF}" ] || return 0/
M33|what was seen is not forgotten|s/ helped="" on="" onrow="" plain="" ;;$/ helped="" ;;/
M13|the words of the file are taken as they are|s/^        case "${v}" in \*\[!0-9\]\*.*$/        eval "${k}=${v}" ;;/
MUT
  CHECKS=$C
fi
[ "$FAILS" = 0 ] && echo "SLEEP RETURN PASSED: $CHECKS checks" || echo "SLEEP RETURN FAILED: $FAILS"
[ "$FAILS" = 0 ]
