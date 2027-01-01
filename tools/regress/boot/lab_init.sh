# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
# What the init of a test runs just before its boot sequence (uml_pc.py puts it there): the firmware and the person of
# the case, a power cut at one of the commands that change the disk, and no waits. /lab.conf says the case:
#   LAB_SB=yes         the kernel was started with Secure Boot (its word in /sys/kernel/security/hades/seal)
#   LAB_PRESS=<mode>   who is at the computer (lab_press.c); nobody without it
#   LAB_THEN_TYPES=yes the one who answers presses nothing more once the answer is taken (crypt_start_test.py)
#   LAB_CUT=<n>        the power goes at the command n; LAB_CUT_HOW: before (nothing of it is done), half (a file half
#                      written), and with "sync" also all that was written before is on the disk
#   LAB_HOLD=yes       every command that changes the disk is said, and waits until whoever runs this has copied the disks
#                      (Pc.start, hold); synced: with all that was written before on the disk, and, where the command writes a
#                      file, it waits once more with half of it
#   LAB_UPDATE=yes     the update in the folder was already proven one of the update channel, and the settings copied; placed:
#                      it was placed there by hand, and the settings copied; other: it is another build chosen in the settings
#                      (Pc.another), the client of the update channel has nothing against it, and the settings copied
#   LAB_TRIAL=yes      an update goes on trial as on a computer with room to spare (trial_test.py): LAB_ROOM, the KiB that the
#                      storage has to have free for the copy of a version that lived to stay; LAB_EFI=yes, GRUB started it;
#                      LAB_ENTER=<n>, that many times Enter was typed (what the init asks takes the first five as typed before)
. /lab.conf
if [ "$LAB_TRIAL" = yes ]; then
  HADES_UPDATE_CLIENT=/usr/lib/libreelec/lab-client.py
  HADES_TRIAL_ROOM=${LAB_ROOM:-1024}
  HADES_TRIAL_EFI=/lab-no-efi
  [ "$LAB_EFI" != yes ] || HADES_TRIAL_EFI=/etc
  : >/lab.enter
  while [ "${LAB_ENTER:-0}" -gt 0 ]; do
    echo >>/lab.enter
    LAB_ENTER=$((LAB_ENTER - 1))
  done
  exec </lab.enter
fi
mount -t tmpfs tmpfs /sys/kernel/security
mkdir /sys/kernel/security/hades
echo "secureboot=${LAB_SB:-no}" >/sys/kernel/security/hades/seal
: >/sys/kernel/security/lockdown
[ -d /lab-efivars ] && cp -r /lab-efivars /hades-efivars
HADES_SYSTEM_ASK=${LAB_ASK:-3} HADES_DRIVE_ASK=${LAB_ASK:-3}
: >/dev/.lab-ask
hades-ask() {
  : >/dev/.lab-ask
  sed 's/^/LAB VERITY /' /tmp/hades-verity.log >/dev/console 2>/dev/null
  echo "LAB ASKS ($2)" >/dev/console
  { /usr/bin/busybox usleep 500000; echo "LAB CTRL-ALT-DEL $(cat /proc/sys/kernel/ctrl-alt-del)" >/dev/console; } &
  /usr/bin/hades-ask "$1" "$2" /dev/.lab-ask /dev/input /sys/class/input /proc
  LAB_RC=$?
  cat /dev/.lab-ask >/dev/console
  # (who answered lets go of the keys: another one types from here on)
  [ "$LAB_THEN_TYPES" != yes ] || : >/dev/.lab-ask
  echo "LAB ANSWER $LAB_RC" >/dev/console
  return $LAB_RC
}
case "$LAB_PRESS" in
  "") ;;
  typist) lab_press typist /dev/tty1 & ;;
  once | always | wrong | again) lab_press $LAB_PRESS /dev/.lab-ask & ;;
  *) lab_press $LAB_PRESS & ;;
esac
usleep() { /usr/bin/busybox usleep 20000; }
clear() { :; }
lab_reboot() {
  echo "LAB REBOOT" >/dev/console
  /usr/bin/busybox sync
  /usr/bin/busybox poweroff -f
  /usr/bin/busybox sleep 60
}
# the power goes: the computer that runs this kills it at that line
lab_gone() {
  [ "${LAB_CUT_HOW#*sync}" = "$LAB_CUT_HOW" ] || /usr/bin/busybox sync
  echo "LAB CUT $LAB_CUT: $*" >/dev/console
  while :; do /usr/bin/busybox sleep 60; done
}
# half of the file that a command writes, or copies (1: this one writes none)
lab_half() {
  local a b
  case "$1" in
    dd) a=$(echo "$*" | sed -n 's/.* if=\([^ ]*\).*/\1/p'); b=$(echo "$*" | sed -n 's/.* of=\([^ ]*\).*/\1/p') ;;
    cp) for b; do :; done; a=$2; [ $# = 3 ] && [ -f "$2" ] || a="" ;;
  esac
  [ -n "$a" ] && [ -f "$a" ] && [ ! -d "$b" ] || return 1
  /usr/bin/busybox dd if="$a" of="$b" bs=4096 count=$(( $(stat -t "$a" | awk '{print $2}') / 8192 + 1 )) 2>/dev/null
  /usr/bin/busybox sync
}
# said, and nothing more is done until its number comes from the one who runs this
lab_hold() {
  local go n=$(cat /dev/.lab-hold)
  n=$((n + 1))
  echo $n >/dev/.lab-hold
  echo "LAB HOLD $*" >/dev/console
  while [ "$go" != "$n" ]; do
    read -r go </dev/tty2 || { echo "LAB HOLD WITHOUT ANSWER $n" >/dev/console; sleep 1; }
  done
}
if [ -n "$LAB_HOLD" ]; then
  echo 0 >/dev/.lab-hold
  # (kept open: a console that nobody has open forgets what was typed)
  exec 9</dev/tty2
fi
# (counted in a file: many of them run in a subshell)
echo 0 >/dev/.lab-step
lab_step() {
  local n
  case "$*" in
    sync* | *flash* | *storage* | *sysroot* | hades-verity*) ;;
    *) return 0 ;;
  esac
  read -r n </dev/.lab-step
  n=$((n + 1))
  echo $n >/dev/.lab-step
  [ -z "$LAB_STEPS" ] || echo "LAB STEP $n: $*" >/dev/console
  case "$LAB_HOLD" in
    yes) lab_hold "$n before: $*" ;;
    synced)
      /usr/bin/busybox sync
      lab_hold "$n sync: $*"
      ! lab_half "$@" || lab_hold "$n half-sync: $*"
      ;;
  esac
  [ "$n" = "$LAB_CUT" ] || return 0
  case "$LAB_CUT_HOW" in half*) lab_half "$@" ;; esac
  lab_gone "$*"
}
cp() { lab_step cp "$@"; /usr/bin/busybox cp "$@"; }
mv() { lab_step mv "$@"; /usr/bin/busybox mv "$@"; }
rm() { lab_step rm "$@"; /usr/bin/busybox rm "$@"; }
dd() { lab_step dd "$@"; /usr/bin/busybox dd "$@"; }
sync() { lab_step sync "$@"; /usr/bin/busybox sync "$@"; }
mkdir() { lab_step mkdir "$@"; /usr/bin/busybox mkdir "$@"; }
# (what was not synced must not be on the disk: a kernel writes it by itself after some seconds, which a real computer does
# not reach here and a slow one does, and a missing sync would not be seen)
echo 0 >/proc/sys/vm/dirty_writeback_centisecs
mount() {
  case "$*" in *remount*) lab_step mount "$@" ;; esac
  /usr/bin/busybox mount "$@" || return $?
  case "$*" in *rw*" /storage") /usr/bin/busybox mount -o remount,rw,noatime,commit=3600 /storage ;; esac
  return 0
}
chroot() { case "$*" in *" refuse "* | *rmdir*) lab_step "storage: $*" ;; esac; /usr/bin/busybox chroot "$@"; }
umount() { case "$*" in *sysroot | *flash) lab_step umount "$@" ;; esac; /usr/bin/busybox umount "$@"; }
hades-verity() { case "$1" in seal | put | drop) lab_step hades-verity "$@" ;; esac; /usr/bin/hades-verity "$@"; }
if [ "$LAB_UPDATE" = yes ]; then
  hades_update_gate() { return 0; }
  hades_sb_proof() { return 0; }
  hades_update_incoming() { return 0; }
  hades_update_backup() { return 0; }
elif [ "$LAB_UPDATE" = placed ]; then
  hades_update_backup() { return 0; }
elif [ "$LAB_UPDATE" = other ]; then
  hades_update_incoming() { return 0; }
  hades_update_backup() { return 0; }
fi
# (the start in which hades-sb-renew puts a new key and certificate in their places, without its EFI variables)
if [ -f /lab.renew ]; then
  hades_sb_renew() {
    local cer
    hades_decisions_read
    cer=$(md5sum </sysroot/flash/HADES-SB.CER)
    mount -o remount,rw /sysroot/flash
    cp /lab.new.cer /sysroot/flash/HADES-SB.CER
    cp /lab.new.slot /sysroot$HADES_SB_SLOT
    mount -o remount,ro /sysroot/flash
    [ "$(md5sum </sysroot/flash/HADES-SB.CER 2>/dev/null)" = "$cer" ] || hades_decisions_again
  }
fi
