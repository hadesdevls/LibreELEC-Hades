#!/bin/sh

# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades

# Whether the PC comes back from its sleeps, and what may be done where it does not.
#
# Before each sleep a mark goes to the storage, and after it the mark is taken away: a start that finds one follows a
# sleep that the PC did not come back from. Why it did not may be nothing of ours: the power of the room was cut, or the
# drive was moved to another PC. An AMD processor of the Zen family keeps what reset it, and the kernel says it at the
# next start ("x86/amd: Previous system reset reason", arch/x86/kernel/cpu/amd.c): the power button held for four
# seconds or the reset button after a sleep are somebody in front of a PC that was on and did not answer, which a cut of
# the power is not. Only that counts as "hung" here; anything else is counted and nothing is changed for it alone.
#
# USB4. On some PCs with a USB4 controller of AMD the PC hangs while it wakes with the driver of that controller
# (thunderbolt) loaded, and wakes without it, with any Linux; on some others the PC does not get to its deepest sleep
# without the driver. So it is as the kernel does it, until a PC is seen to hang: one that hung after a sleep with that
# driver, or that did not come back from two sleeps in a row, sleeps without it from then on: the driver is taken away
# right before the sleep and put back right after it. This PC alone (the choice is kept under the name of its board, as
# a drive may start several), only while nothing is connected through USB4 (a dock or a drive of Thunderbolt would lose
# its connection under the files it has open), said on the screen, and as the person wants in the settings (System >
# Sleep). Where it does not help either, the driver stays again and the settings propose to turn the PC off instead.
#
# usage: sleep-return.sh pre <kind>    (systemd-sleep, before: sleep.d/hades-wake)
#        sleep-return.sh post <kind>   (after)
#        sleep-return.sh start         (hades-sleep-return.service: what the last sleep before this start came to)
#        sleep-return.sh state         (for the settings and the diagnostics: "<key> <value>" lines, nothing is written)
#        sleep-return.sh usb4 with|without|auto   (the person chose; auto: as it is decided here)
#        sleep-return.sh told          (the news was said on the screen)
# HADES_SYSFS, HADES_RUN, HADES_KMSG, HADES_SLEEPS, HADES_BOOT_ID, HADES_MODPROBE and HADES_DMESG stand for /sys, /run,
# /dev/kmsg, the folder of the storage, the kernel's name of this start, modprobe and dmesg in a test.

SYSFS="${HADES_SYSFS:-/sys}"
RUN="${HADES_RUN:-/run}"
KMSG="${HADES_KMSG:-/dev/kmsg}"
DIR="${HADES_SLEEPS:-/storage/.cache/hades-sleep}"
BOOT_ID="${HADES_BOOT_ID:-/proc/sys/kernel/random/boot_id}"
MODPROBE="${HADES_MODPROBE:-modprobe}"
DMESG="${HADES_DMESG:-dmesg}"
MARK="${DIR}/asleep"
OUT="${RUN}/hades-sleep-usb4"

say() { echo "hades-sleep: $*" >> "${KMSG}" 2>/dev/null || echo "hades-sleep: $*" >&2; }
one() { local l=""; IFS= read -r l 2>/dev/null < "$1"; echo "${l}"; }

# this PC: the names of its board and its model, and a short name for its file
pc_words() {
  local d="${SYSFS}/class/dmi/id"
  echo "$(one "${d}/board_vendor") $(one "${d}/board_name") $(one "${d}/product_name")" | tr -s ' \t' ' ' | tr -cd ' -~' | sed 's/^ //; s/ $//' | cut -c1-120
}
pc_key() { pc_words | md5sum | cut -c1-12; }

# the values of this PC (or of the one of key $1); a file that is not one of ours gives none
FIELDS="returned lost row last usb4 by out helped news"
read_pc() {
  local k v
  returned=0 lost=0 row=0 last="" usb4=with by="" out=0 helped="" news=""
  FILE="${DIR}/${1:-$(pc_key)}"
  [ -f "${FILE}" ] && [ ! -L "${FILE}" ] || return 0
  while read -r k v; do
    case "${k} ${v}" in
      "returned "[0-9]* | "lost "[0-9]* | "row "[0-9]* | "out "[0-9]* | "last "[0-9]*)
        case "${v}" in *[!0-9]* | ????????????*) ;; *) eval "${k}=${v}" ;; esac ;;
      "usb4 with" | "usb4 without" | "by hades" | "by person" | "helped no" | "news usb4" | "news off") eval "${k}=${v}" ;;
    esac
  done < "${FILE}"
}
write_pc() {
  local k v
  mkdir -p "${DIR}" && [ ! -L "${DIR}" ] || return 1
  rm -f "${FILE}.new"
  for k in ${FIELDS}; do
    eval "v=\${${k}}"
    [ -z "${v}" ] || echo "${k} ${v}"
  done > "${FILE}.new" && mv -f "${FILE}.new" "${FILE}"
}

# "bound" where a USB4 controller of AMD has its driver; "plugged" where something is connected through USB4 (a router
# that is not the one of the controller, or another PC); "" without one
usb4_now() {
  local d l n="" p=""
  for d in "${SYSFS}"/bus/pci/devices/*; do
    [ "$(one "${d}/class")" = 0x0c0340 ] && [ "$(one "${d}/vendor")" = 0x1022 ] || continue
    l=$(readlink "${d}/driver" 2>/dev/null)
    [ "${l##*/}" = thunderbolt ] && n=bound
  done
  [ -n "${n}" ] || return 0
  for d in "${SYSFS}"/bus/thunderbolt/devices/[0-9]*-*; do
    [ -e "${d}" ] || continue
    case "${d##*/}" in
      *:* | *.* | *-0) ;;
      *) p=plugged ;;
    esac
  done
  echo "${p:-${n}}"
}

# one of the reasons that the kernel says for the reset before this start is somebody (or a watchdog) in front of a PC
# that was on and did not answer
was_stuck() {
  ${DMESG} 2>/dev/null | grep -q -E 'x86/amd: Previous system reset reason \[0x[0-9a-f]+\]: (power button was pressed for 4 seconds|system reset pin BP_SYS_RST_L was tripped|hardware watchdog timer expired|internal CPU shutdown event occurred)'
}

# the driver goes, in fifteen seconds at most (the sleep waits for this)
take_away() {
  local i=0
  "${MODPROBE}" -r thunderbolt 2>/dev/null &
  while kill -0 $! 2>/dev/null; do
    [ ${i} -lt 150 ] || return 1
    usleep 100000
    i=$((i + 1))
  done
  wait $!
}

pre() {
  local how
  how=$(usb4_now)
  rm -f "${OUT}"
  read_pc
  if [ "${usb4}" = without ] && [ "${how}" = bound ]; then
    if take_away; then
      how=out
      echo out > "${OUT}" 2>/dev/null
      say "asleep without the driver of USB4 (thunderbolt), as this PC does; it comes back after the sleep"
    else
      say "the driver of USB4 (thunderbolt) could not be taken away for this sleep"
    fi
  elif [ "${usb4}" = without ] && [ "${how}" = plugged ]; then
    say "something is connected through USB4: its driver (thunderbolt) stays for this sleep"
  fi
  mkdir -p "${DIR}" 2>/dev/null && [ ! -L "${DIR}" ] || return 0
  rm -rf "${MARK}.new"
  echo "asleep-1 $(pc_key) $(one "${BOOT_ID}") $(date +%s) ${how:-none}" > "${MARK}.new" 2>/dev/null || return 0
  sync "${MARK}.new" && mv -f "${MARK}.new" "${MARK}" && sync "${DIR}"
}

post() {
  local w key boot at how rest
  if [ -f "${OUT}" ]; then
    # (first of all: a device plugged while the PC slept has to be found)
    rm -f "${OUT}"
    "${MODPROBE}" thunderbolt 2>/dev/null || say "the driver of USB4 (thunderbolt) did not come back"
  fi
  [ -f "${MARK}" ] && [ ! -L "${MARK}" ] || return 0
  read -r w key boot at how rest < "${MARK}"
  rm -f "${MARK}"
  [ "${w}" = asleep-1 ] && [ "${key}" = "$(pc_key)" ] || return 0
  read_pc
  returned=$((returned + 1)) row=0
  [ "${how}" != out ] || out=$((out + 1))
  write_pc
}

start() {
  local w key boot at how rest stuck="" when
  [ -f "${MARK}" ] && [ ! -L "${MARK}" ] || { rm -rf "${MARK}"; return 0; }
  read -r w key boot at how rest < "${MARK}"
  [ "${boot}" != "$(one "${BOOT_ID}")" ] || return 0
  rm -f "${MARK}"
  case "${w} ${key}" in "asleep-1 "*[!0-9a-f]* | "asleep-1 ") return 0 ;; "asleep-1 "????????????) ;; *) return 0 ;; esac
  case "${at}" in '' | *[!0-9]*) at=0 ;; esac
  if [ "${key}" != "$(pc_key)" ]; then
    say "this drive was asleep in another PC, and starts here: nothing is known of that sleep"
    return 0
  fi
  read_pc
  lost=$((lost + 1)) row=$((row + 1)) last=${at}
  was_stuck && stuck=yes
  when=$(date -u -d "@${at}" '+%Y-%m-%d %H:%M UTC' 2>/dev/null)
  say "the PC did not come back from the sleep of ${when:-a day that is not known} (${row} in a row, ${lost} of $((returned + lost)) in all${stuck:+; its buttons had to be used})"
  if [ -n "${stuck}" ] || [ "${row}" -ge 2 ]; then
    if [ "${how}" = bound ] && [ "${usb4}" = with ] && [ "${by}" != person ] && [ -z "${helped}" ]; then
      usb4=without by=hades news=usb4
      say "it sleeps without the driver of USB4 (thunderbolt) from now on: System > Sleep of the settings has it"
    else
      if [ "${how}" = out ] && [ "${by}" = hades ]; then
        # (it hung without the driver too: the driver was not it)
        usb4=with by="" helped=no
        say "without the driver of USB4 (thunderbolt) it did not come back either: the driver stays from now on"
      fi
      # (said again only after it has come back once in between)
      [ "${row}" -gt 2 ] || news=off
    fi
  fi
  write_pc
}

state() {
  local now
  now=$(usb4_now)
  read_pc
  echo "pc $(pc_words)"
  echo "controller ${now:-none}"
  for w in ${FIELDS}; do eval "v=\${${w}}"; echo "${w} ${v}"; done
}

case "$1" in
  pre) pre ;;
  post) post ;;
  start) start ;;
  state) state ;;
  usb4)
    read_pc
    case "$2" in
      with | without) usb4=$2 by=person ;;
      auto) usb4=with by="" helped="" ;;
      *) exit 2 ;;
    esac
    news=""
    write_pc || exit 1
    say "the driver of USB4 (thunderbolt) while the PC sleeps: $2, chosen in the settings"
    ;;
  told)
    read_pc
    news=""
    write_pc || exit 1
    ;;
  *)
    echo "usage: sleep-return.sh pre | post | start | state | usb4 with|without|auto | told"
    exit 2
    ;;
esac
exit 0
