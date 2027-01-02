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
# A PC that turns itself on again (3.1.1). On some PCs with such a controller (a GMKtec K12 was the first one told of) a
# sleep with its driver goes well, and yet the PC starts by itself right after it is turned off later; without that driver
# it stays off. Nothing that is done while the PC is turned off helps: the kernel stops the driver there as it does when it
# is taken away (nhi_pci_shutdown, drivers/thunderbolt/pci.c), so what is done is the same as above, in each sleep. No
# firmware says why a PC was turned on, but its clock goes on meanwhile. A mark goes to the storage as the PC is turned off
# or restarts, with the time of that clock, and the next start compares. The shortest restart of this PC is how long it
# takes from there to the kernel with nobody at it. One that was turned off and took no longer than that (2 s more at
# most, which nobody has time to press a button in), or up to 15 s more twice in a row, turned itself on. Somebody who
# turned it on right away both times looks the same, so what is said on the screen is only that it was on again. It is held against the driver only where the PC slept with
# it since its start, more often than it did without having slept, which is something else (a receiver, the network); and
# where it turns itself on after sleeps without the driver too, the driver stays again.
#
# usage: sleep-return.sh pre <kind>    (systemd-sleep, before: sleep.d/hades-wake)
#        sleep-return.sh post <kind>   (after)
#        sleep-return.sh start         (hades-sleep-return.service: what the last sleep before this start came to, and
#                                      whether the PC turned itself on)
#        sleep-return.sh off           (the same service as it is stopped: the PC is turned off or restarts)
#        sleep-return.sh state         (for the settings and the diagnostics: "<key> <value>" lines, nothing is written)
#        sleep-return.sh usb4 with|without|auto   (the person chose; auto: as it is decided here)
#        sleep-return.sh told          (the news was said on the screen)
# HADES_SYSFS, HADES_RUN, HADES_KMSG, HADES_SLEEPS, HADES_BOOT_ID, HADES_UPTIME, HADES_RELEASE, HADES_MODPROBE and
# HADES_DMESG stand for /sys, /run, /dev/kmsg, the folder of the storage, the kernel's name of this start, how long ago it
# was, the name of the build, modprobe and dmesg in a test.

SYSFS="${HADES_SYSFS:-/sys}"
RUN="${HADES_RUN:-/run}"
KMSG="${HADES_KMSG:-/dev/kmsg}"
DIR="${HADES_SLEEPS:-/storage/.cache/hades-sleep}"
BOOT_ID="${HADES_BOOT_ID:-/proc/sys/kernel/random/boot_id}"
UPTIME="${HADES_UPTIME:-/proc/uptime}"
RELEASE="${HADES_RELEASE:-/etc/release}"
MODPROBE="${HADES_MODPROBE:-modprobe}"
DMESG="${HADES_DMESG:-dmesg}"
MARK="${DIR}/asleep"
OUT="${RUN}/hades-sleep-usb4"
OFF="${DIR}/off"
# how the driver was in the sleeps since this start: in one of them at least, as that is what counts
SLEPT="${RUN}/hades-slept"
# seconds: a PC that is turned off takes this much longer than a restart at most where nobody touched it, and where
# somebody could have; and no restart that takes longer than this is one (another system in between, a question)
ALONE=2 SOON=15 RESTART=90

say() { echo "hades-sleep: $*" >> "${KMSG}" 2>/dev/null || echo "hades-sleep: $*" >&2; }
one() { local l=""; IFS= read -r l 2>/dev/null < "$1"; echo "${l}"; }

# this PC: the names of its board and its model, and a short name for its file
pc_words() {
  local d="${SYSFS}/class/dmi/id"
  echo "$(one "${d}/board_vendor") $(one "${d}/board_name") $(one "${d}/product_name")" | tr -s ' \t' ' ' | tr -cd ' -~' | sed 's/^ //; s/ $//' | cut -c1-120
}
pc_key() { pc_words | md5sum | cut -c1-12; }

# the values of this PC (or of the one of key $1); a file that is not one of ours gives none
# (restart: the shortest one, in seconds; on: how many times it turned itself on after a sleep, onrow in a row, plain
# without one; why: what the driver is taken away for, a PC that hung or, with "on", one that turned itself on)
FIELDS="returned lost row last usb4 by why out helped news restart on onrow plain"
read_pc() {
  local k v
  returned=0 lost=0 row=0 last="" usb4=with by="" why="" out=0 helped="" news="" restart="" on="" onrow="" plain=""
  FILE="${DIR}/${1:-$(pc_key)}"
  [ -f "${FILE}" ] && [ ! -L "${FILE}" ] || return 0
  while read -r k v; do
    case "${k} ${v}" in
      "returned "[0-9]* | "lost "[0-9]* | "row "[0-9]* | "out "[0-9]* | "last "[0-9]* | "restart "[0-9]* | "on "[0-9]* | "onrow "[0-9]* | "plain "[0-9]*)
        case "${v}" in *[!0-9]* | ????????????*) ;; *) eval "${k}=${v}" ;; esac ;;
      "usb4 with" | "usb4 without" | "by hades" | "by person" | "why on" | "helped no" | "news usb4" | "news off" | "news on") eval "${k}=${v}" ;;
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
  case "${how}:$(one "${SLEPT}")" in
    bound:* | plugged: | plugged:[!b]* | out: | out:none | none:) echo "${how}" > "${SLEPT}" 2>/dev/null ;;
  esac
}

# the clock of the board, in seconds: it goes on while the PC is off, and what matters here is only how far it went
board_clock() {
  local t
  t=$(one "${SYSFS}/class/rtc/rtc0/since_epoch")
  case "${t}" in '' | *[!0-9]* | ????????????*) return 1 ;; esac
  echo "${t}"
}
build() { one "${RELEASE}" | tr -cd 'A-Za-z0-9._-' | cut -c1-80; }

# what systemd does with the PC, asked for two seconds at most: poweroff, reboot or something else
leaving() {
  local asked late
  systemctl list-jobs --no-legend 2>/dev/null > "${RUN}/hades-leaving" &
  asked=$!
  (sleep 2; kill ${asked}) >/dev/null 2>&1 &
  late=$!
  wait ${asked}
  kill ${late} 2>/dev/null
  sed -n -E 's/^.* (poweroff|reboot|halt|kexec|soft-reboot)\.target .*$/\1/p' "${RUN}/hades-leaving" | head -n 1
  rm -f "${RUN}/hades-leaving"
}

off() {
  local kind clock
  kind=$(leaving)
  rm -rf "${OFF}"
  case "${kind}" in
    reboot) ;;
    # (not one that is to turn itself on, for a recording)
    poweroff) [ -z "$(one "${SYSFS}/class/rtc/rtc0/wakealarm")" ] || return 0 ;;
    *) return 0 ;;
  esac
  clock=$(board_clock) || return 0
  mkdir -p "${DIR}" 2>/dev/null && [ ! -L "${DIR}" ] || return 0
  rm -rf "${OFF}.new"
  echo "off-1 $(pc_key) $(one "${BOOT_ID}") ${clock} ${kind} $(one "${SLEPT}" | grep -x -E 'bound|plugged|out|none' || echo no) $(build)" > "${OFF}.new" 2>/dev/null || return 0
  sync "${OFF}.new" && mv -f "${OFF}.new" "${OFF}"
}

# whether the PC turned itself on, as said above
turned_on() {
  local w key boot clock kind slept made rest now up gap late
  [ -f "${OFF}" ] && [ ! -L "${OFF}" ] || { rm -rf "${OFF}"; return 0; }
  read -r w key boot clock kind slept made rest < "${OFF}"
  [ "${boot}" != "$(one "${BOOT_ID}")" ] || return 0
  rm -f "${OFF}"
  [ "${w}" = off-1 ] && [ "${key}" = "$(pc_key)" ] || return 0
  case "${clock}" in '' | *[!0-9]* | ????????????*) return 0 ;; esac
  now=$(board_clock) || return 0
  up=$(one "${UPTIME}")
  up=${up%%.*}
  case "${up}" in '' | *[!0-9]* | ????????*) return 0 ;; esac
  gap=$((now - up - clock))
  [ "${gap}" -gt 0 ] || return 0
  read_pc
  if [ "${kind}" = reboot ]; then
    # (an update restarts once more on its way)
    if [ "${made}" = "$(build)" ] && [ "${gap}" -le "${RESTART}" ] && [ "${gap}" -lt "${restart:-999}" ]; then
      restart=${gap}
      write_pc
    fi
    return 0
  fi
  [ "${kind}" = poweroff ] && [ -n "${restart}" ] || return 0
  late=$((gap - restart))
  if [ "${late}" -gt "${SOON}" ]; then
    [ "${slept}" = no ] || [ -z "${onrow}" ] || { onrow=""; write_pc; }
    return 0
  fi
  if [ "${slept}" = no ]; then
    plain=$((${plain:-0} + 1))
    write_pc
    say "the PC was on again ${gap} s after it was turned off (a restart of it takes ${restart} s), and it had not slept: a button, a receiver, a keyboard or the network may turn it on"
    return 0
  fi
  on=$((${on:-0} + 1)) onrow=$((${onrow:-0} + 1))
  say "the PC was on again ${gap} s after it was turned off (a restart of it takes ${restart} s), and it had slept before (the driver of USB4 during the sleep: ${slept}; ${onrow} in a row, ${on} in all)"
  if [ "${late}" -le "${ALONE}" ] || [ "${onrow}" -ge 2 ]; then
    if [ "${slept}" = bound ] && [ "${usb4}" = with ] && [ "${by}" != person ] && [ -z "${helped}" ] &&
       [ "${on}" -gt "${plain:-0}" ]; then
      usb4=without by=hades why=on news=on onrow=""
      say "it sleeps without the driver of USB4 (thunderbolt) from now on: System > Sleep of the settings has it"
    elif [ "${slept}" = out ] && [ "${by}" = hades ] && [ "${why}" = on ]; then
      usb4=with by="" why="" helped=no onrow=""
      say "it turned itself on without the driver of USB4 (thunderbolt) too: the driver stays from now on"
    fi
  fi
  write_pc
}

asleep() {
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
      if [ "${how}" = out ] && [ "${by}" = hades ] && [ "${why}" != on ]; then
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
  start)
    asleep
    turned_on
    ;;
  off) off ;;
  state) state ;;
  usb4)
    read_pc
    case "$2" in
      with | without) usb4=$2 by=person why="" ;;
      auto) usb4=with by="" why="" helped="" on="" onrow="" plain="" ;;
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
    echo "usage: sleep-return.sh pre | post | start | off | state | usb4 with|without|auto | told"
    exit 2
    ;;
esac
exit 0
