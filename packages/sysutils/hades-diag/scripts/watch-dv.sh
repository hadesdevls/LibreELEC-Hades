#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# Hades diagnostics: for up to 4 hours after boot, capture the output state about 15 s after each time Kodi logs
# "DVBridge: native Dolby Vision output started", into during-dv-K/ (K = 1 to 6) of the folder of this start
# (hades-diag/start-N; N is the argument, from start.sh): the HDMI
# connector properties with the Dolby VSIF blob (modetest, only on the devices that Kodi is the master of, so it never
# becomes DRM master), the atomic state (debugfs), the connectors and the end of Kodi's log (redacted). Read-only.
# Also after each "DVBridge: native Dolby Vision output ended", into after-dv-K/ (K = 1 to 6) of that folder,
# 5 s and 30 s later: the kernel log (NVIDIA Xid and display errors), the connectors, the connector
# properties, the atomic state, the GPU state and the end of Kodi's log, each copied to the boot partition at
# once, so that a forced power-off (the display lost after leaving Dolby Vision) does not lose them.
# Where amdgpu offers the tunnel on a display core of DCE (Radeon RX 400 and RX 500, and Vega with it on), the capture
# during Dolby Vision also has crc.txt: the CRC that the card computes of its output, for 12 frames (crc_dce()).
# Also keeps a storage timeline in RAM, copied by shutdown.sh: every second for up to 4 hours, the uptime, the
# writes completed, ms spent writing, requests in flight, ms busy, flushes and ms flushing of the device that holds
# /storage (/sys/block/<dev>/stat); of every other disk (a drive with films under /var/media, a disc drive), as
# <disk>=reads,sectors read,ms reading,writes,ms writing,requests in flight,ms busy, on each line where one of
# these changed or a request is in flight (an idle disk takes no room), with a line "# <uptime> other disks: ..."
# whenever which disks there are, or which of them something is mounted from under /var/media, changes (looked
# at every 10 s); and the Kodi threads in uninterruptible sleep (state D) at that moment with
# the kernel function they wait in (wchan: a vblank wait during Dolby Vision is not storage I/O). Every 10 s it
# also records the GPU performance state, clocks, load, PCIe link, power, what holds its clocks down and its
# video memory used and total (nvidia-smi, when present, at the lowest processor and disk priority), and, every
# 10 s and at once when it changes, where
# the power comes from: the status of each battery and whether each mains or USB supply is online
# (power_supply; a laptop on its charger).
# The same for an AMD GPU (amdgpu: load, current core clock, and the video memory and the GTT in use, every 10 s
# in the timeline), and during Dolby Vision a file gpu-amd.txt with five readings a second apart of its load,
# clocks, temperature, power, the video memory, the part of it that the processor reaches and the GTT, each used
# and total, and power policy. With the NVIDIA driver loaded, the capture during Dolby Vision starts with one query of
# nvidia-smi (nvidia-smi.txt: performance state, clocks, what holds them down, power and its limits,
# temperatures, video memory and what each process takes of it), at the lowest processor and disk priority,
# stopped after 10 s, and state.txt says when it began and ended; the rest of that capture waits 12 s after
# it, so that the 10-s lines of kodi.log tell
# what the query cost the video, if anything, apart from what the rest of the capture costs.
# Each capture has build.txt, the build that made it (folder.sh).
# Every file of a capture goes through the filter of the diagnostics (redact.sh tree: addresses, serial
# numbers, UUIDs, SSH keys, network names and the name of the system become markers) before it is copied,
# and the end of Kodi's log through the filter for logs where it is taken; without the filter nothing is
# copied. The folder of the start is made this start's before anything goes into it (folder.sh).
(
dev=$(awk '$2 == "/storage" { print $1 }' /proc/mounts)
part=${dev#/dev/}
# (an encrypted storage is mounted from a mapping: the partition under it)
for p in "/sys/class/block/$(basename "$(readlink -f "$dev")")"/slaves/*; do [ -e "$p" ] && part=${p##*/}; done
if [ -e "/sys/block/$part" ]; then blk=$part; else blk=$(basename "$(readlink -f "/sys/class/block/$part/.." 2>/dev/null)"); fi
st=/sys/block/$blk/stat
L=/run/hades-io.log
[ -r "$st" ] || exit 0
echo "# uptime writes write_ms in_flight busy_ms flushes flush_ms kodi_D_threads(name:wchan) [cpu=busy%,kodi%,meanMHz,maxMHz,tempC,v|m] [gpu=pstate,MHz,memMHz,load%,dec%,pcie_gen,pcie_width,W,clock_event_reasons,memUsedMiB,memTotalMiB] [amd=load%,coreMHz,vramUsedMiB,gttUsedMiB] [pwr=supply:status,...] [<disk>=reads,sectors_read,read_ms,writes,write_ms,in_flight,busy_ms ...] (device $blk)" > $L
# Hades: a file of amdgpu that holds a number of bytes (mem_info_vram_used and the like), in MiB, rounded down;
# nothing where it is not there or holds no number
mib() {
  local v
  v=$(cat "$1" 2>/dev/null)
  case "$v" in ''|*[!0-9]*) return 0 ;; esac
  echo $((v / 1048576))
}
# The other disks: every block device but the one of /storage, a loop device, a RAM disk, a mapping or a network
# block device (their names, which are made of letters and digits only)
others() {
  o=""
  for b in /sys/block/*; do
    n=${b##*/}
    case $n in "$blk" | loop* | ram* | zram* | dm-* | nbd* | *[!a-z0-9]*) continue ;; esac
    [ -r $b/stat ] && o="$o $n"
  done
  echo "$o"
}
# Of those ($1), the ones that something is mounted from under /var/media (the disk or one of its partitions)
media() {
  m=""
  for n in $1; do
    awk -v n="$n" '$2 ~ /^\/var\/media\// && $1 ~ ("^/dev/" n "(p?[0-9]+)?$") { f = 1 } END { exit !f }' /proc/mounts 2>/dev/null && m="$m $n"
  done
  echo "${m:- none}"
}
disks=""
lastdisks=""
# Where the power comes from: each battery's status (Charging, Discharging, Full, Not_charging) and each mains or
# USB supply's online (1 or 0), as "BAT0:Charging,ADP1:1"; empty without any (a desktop)
pwr() {
  s=""
  for p in /sys/class/power_supply/*; do
    [ -r "$p/type" ] || continue
    case "$(cat "$p/type" 2>/dev/null)" in
      Battery) v=$(cat "$p/status" 2>/dev/null | tr ' ' '_') ;;
      Mains | USB*) v=$(cat "$p/online" 2>/dev/null) ;;
      *) continue ;;
    esac
    s="$s${s:+,}${p##*/}:${v:-?}"
  done
  echo "$s"
}
# Hades: the processors in the 10-s lines (cpu=): their use since the line before, in % of all of them; Kodi's, in %
# of one processor; their clocks, the mean and the largest (MHz, scaling_cur_freq); the temperature of the processor
# (the first sensor of k10temp, coretemp or zenpower); and whether Kodi plays a video (v: a thread of a video stream
# of its player is there) or not (m). What perf.sh measures in a snapshot, every 10 s, to follow the menus and each
# video of the session.
ctemp=""
for h in /sys/class/hwmon/hwmon*; do
  case "$(cat $h/name 2>/dev/null)" in k10temp|coretemp|zenpower) ctemp=$h/temp1_input; break ;; esac
done
lastct=""; lastci=""; lastkt=""; lastup=""
# (into $cl, in this shell: what it keeps for the next line would be lost in a $(...))
cpu() {
  local a t i k s m u
  cl=""
  a=$(cut -d' ' -f1 /proc/uptime); u=${a%.*}${a#*.}
  a=$(head -n 1 /proc/stat)
  set -- $a
  t=$(( $2 + $3 + $4 + $5 + $6 + $7 + $8 + $9 )); i=$(( $5 + $6 ))
  k=0
  if [ -n "$p" ]; then
    s=$(cat /proc/$p/stat 2>/dev/null); s=${s##*") "}
    set -- $s
    [ $# -ge 13 ] && k=$(( ${12} + ${13} ))
  fi
  m=m
  [ -n "$p" ] && cat /proc/$p/task/*/comm 2>/dev/null | grep -q -x -E 'video_thread|VideoPlayerVid.*' && m=v
  if [ -n "$lastct" ] && [ $t -gt $lastct ] && [ $u -gt $lastup ]; then
    cl="$(( 100 * (t - lastct - (i - lastci)) / (t - lastct) )),$(( 100 * (k - lastkt) / (u - lastup) )),$(cat /sys/devices/system/cpu/cpu[0-9]*/cpufreq/scaling_cur_freq 2>/dev/null | awk '{ s += $1; n++; if ($1 > x) x = $1 } END { if (n) printf "%d,%d", s / n / 1000, x / 1000; else printf "," }'),$( [ -n "$ctemp" ] && echo $(( $(cat $ctemp 2>/dev/null || echo 0) / 1000 )) ),$m"
  fi
  lastct=$t; lastci=$i; lastkt=$k; lastup=$u
}
lastw=""
t=0
while [ $t -lt 14400 ]; do
  p=$(pidof kodi.bin)
  d=""
  if [ -n "$p" ]; then
    # the state follows the last ") " of the stat line (the thread name may contain parentheses)
    for tid in $(awk '{ i = match($0, /\) [A-Za-z] [^)]*$/); if (i && substr($0, i + 2, 1) == "D") print $1 }' /proc/$p/task/*/stat 2>/dev/null); do
      d="$d$(cat /proc/$p/task/$tid/comm 2>/dev/null):$(cat /proc/$p/task/$tid/wchan 2>/dev/null),"
    done
  fi
  g=""
  if [ $((t % 10)) -eq 0 ]; then cpu; [ -n "$cl" ] && g=" cpu=$cl"; fi
  # (the query of NVIDIA at the lowest priority of the processor and of the disk, as the one during Dolby Vision: the
  # video comes first; what it answers is the same)
  if [ $((t % 10)) -eq 0 ] && command -v nvidia-smi >/dev/null; then
    g=" gpu=$(nice -n 19 ionice -c 3 nvidia-smi --query-gpu=pstate,clocks.gr,clocks.mem,utilization.gpu,utilization.decoder,pcie.link.gen.current,pcie.link.width.current,power.draw,clocks_event_reasons.active,memory.used,memory.total --format=csv,noheader,nounits 2>/dev/null | tr -d ' ' | head -1)"
  fi
  w=$(pwr)
  if [ -n "$w" ] && { [ "$w" != "$lastw" ] || [ $((t % 10)) -eq 0 ]; }; then
    g="$g pwr=$w"
  fi
  lastw=$w
  if [ $((t % 10)) -eq 0 ]; then
    for c in /sys/class/drm/card[0-9]; do
      [ -r $c/device/gpu_busy_percent ] || continue
      g="$g amd=$(cat $c/device/gpu_busy_percent 2>/dev/null)%,$(sed -n 's/^[0-9]*: *\([0-9]*\)Mhz \*.*/\1/p' $c/device/pp_dpm_sclk 2>/dev/null | head -n 1)MHz"
      # (Hades: the video memory in use, and the system memory that the card has mapped for itself (GTT): on an
      # integrated card the first is the part of the memory that the firmware sets aside for it)
      g="$g,$(mib $c/device/mem_info_vram_used),$(mib $c/device/mem_info_gtt_used)"
    done
  fi
  if [ $((t % 10)) -eq 0 ]; then
    disks=$(others)
    dk="other disks:${disks:- none} (mounted under /var/media:$(media "$disks"))"
    [ "$dk" = "$lastdisks" ] || echo "# $(cut -d' ' -f1 /proc/uptime) $dk" >> $L
    lastdisks=$dk
  fi
  x=""
  for n in $disks; do
    # (a disk that went away since the list was made: its file cannot be opened, and it is left out)
    read -r r1 r2 r3 r4 w1 w2 w3 w4 q k rest 2>/dev/null < /sys/block/$n/stat || continue
    v="$r1,$r3,$r4,$w1,$w4,$q,$k"
    eval "pv=\${io_$n:-}"
    [ "$v" = "$pv" ] && [ "$q" = 0 ] && continue
    eval "io_$n=\$v"
    x="$x $n=$v"
  done
  echo "$(cut -d' ' -f1 /proc/uptime) $(awk '{ print $5, $8, $9, $10, $16, $17 }' $st) $d$g$x" >> $L
  sleep 1
  t=$((t + 1))
done
) >/dev/null 2>&1 &
(
D=/flash/hades-diag
# (the folder of this start)
H=start-${1:-0}
K=/storage/.kodi/temp/kodi.log
R=/usr/lib/hades-diag/redact.sh
. /usr/lib/hades-diag/folder.sh
# Run a command for at most 20 s (the image has no timeout command).
lim() {
  "$@" 2>&1 &
  lp=$!
  ( sleep 20; kill $lp 2>/dev/null ) >/dev/null 2>&1 &
  lw=$!
  wait $lp
  kill $lw 2>/dev/null
}
# The graphics devices that Kodi is the DRM master of (the one it shows itself on, and those whose displays it
# turned off and holds): modetest is run on those only, so that it never becomes the master of a device itself,
# and is never the last to close one, which makes the kernel put its console back there. (A device of which
# Kodi only has the render node open, to decode with, has no master: it is left alone.)
kodi_is_master() {
  awk '$1 == "kodi.bin" && $4 == "y" { f = 1 } END { exit !f }' /sys/kernel/debug/dri/${1#card}/clients 2>/dev/null
}
kodi_cards() {
  for c in /sys/class/drm/card[0-9]*; do
    case ${c##*/} in *-*) continue ;; esac
    kodi_is_master ${c##*/} && echo ${c##*/}
  done
}
# Whether the kernel tells at all who has each graphics device open
clients_readable() {
  for f in /sys/kernel/debug/dri/[0-9]*/clients; do [ -r "$f" ] && return 0; done
  return 1
}
# The outputs of those devices and their properties, one device after another (modetest -D <node>: by the
# name of the driver only the first of two devices of one driver was ever listed). A device that Kodi is not
# the master of is not listed (what is connected to it is in results.txt all the same). Only where the kernel
# does not tell who has the devices open: one listing per display driver, as before this was known.
modetest_all() {
  pidof kodi.bin >/dev/null || { echo "kodi.bin not running: skipped"; return; }
  if clients_readable; then
    cards=$(kodi_cards)
    [ -n "$cards" ] || { echo "Kodi is the DRM master of no graphics device now: skipped"; return; }
    for c in $cards; do
      # (asked again just before the device is opened: Kodi may have ended, or started again, meanwhile)
      kodi_is_master $c || { echo "=== $c: Kodi is not its DRM master any more: skipped"; continue; }
      echo "=== $c ($(basename "$(readlink /sys/class/drm/$c/device/driver)") $(basename "$(readlink -f /sys/class/drm/$c/device)"))"
      lim modetest -D /dev/dri/$c -c
    done
  else
    for m in nvidia_drm:nvidia-drm amdgpu:amdgpu i915:i915 xe:xe; do
      [ -d /sys/module/${m%%:*} ] && { echo "=== ${m#*:}"; lim modetest -M ${m#*:} -c; }
    done
  fi
}
# One writer of the boot partition at a time (the captures run in the background): a lock directory in RAM,
# waited for at most 60 s.
flash_lock() {
  n=0
  while ! mkdir /run/hades-flash.lock 2>/dev/null; do
    n=$((n + 1)); [ $n -le 60 ] || return 1; sleep 1
  done
}
flash_unlock() { rmdir /run/hades-flash.lock 2>/dev/null; }
# The switch: a file at the top of the boot partition whose name starts with DIAG-ON (in any case, and with
# any ending). Looked at before each write: turned off, nothing more is written.
switch_on() { ls /flash 2>/dev/null | grep -qi '^diag-on'; }
# Room on the boot partition: nothing is written with less than 128 MiB free (an update needs room there).
room_left() { [ "$(df -k /flash 2>/dev/null | awk 'END { print $4 + 0 }')" -gt 131072 ]; }
# Lines of a log go through the filter; without it nothing of them is copied.
clean() {
  if [ -f $R ]; then sh $R; else cat >/dev/null; fi
}
# With no room, a note on the partition says so, once: nothing else there would tell why nothing was saved.
no_room() { [ -e $D/NO-ROOM.txt ] || { mkdir -p $D && cp /usr/lib/hades-diag/NO-ROOM.txt $D/; }; }
# Copy the files of $1 into $2 of the folder of this start on the boot partition, each through the filter
# that fits it first, into $1.filtered in RAM (a file that the filter fails on is not copied; without the
# filter, nothing is). The second copy of a capture filters only its new files.
to_flash() {
  switch_on || return 1
  [ -f $R ] || return 1
  sh $R tree $1 $1.filtered
  flash_lock || return 1
  if mount -o remount,rw /flash; then
    if room_left; then
      if own_start $H; then
        rm -f $D/NO-ROOM.txt
        mkdir -p $D/$H/$2 && cp $1.filtered/* $D/$H/$2/ && echo $FILTERED > $D/$H/.filtered
      fi
    else
      no_room
    fi
    mount -o remount,ro /flash
  fi
  flash_unlock
}
output_state() {
  echo "== connectors"
  for c in /sys/class/drm/card*-*; do
    echo "${c##*/}: status=$(cat $c/status 2>/dev/null) enabled=$(cat $c/enabled 2>/dev/null) dpms=$(cat $c/dpms 2>/dev/null)"
  done
}
# The captures after leaving Dolby Vision ($1 = slot): 5 s and 30 s later.
after_dv() {
  S=/tmp/hades-after-dv-$1
  rm -rf $S $S.filtered; mkdir -p $S
  this_build > $S/build.txt
  for w in 5 30; do
    if [ $w = 5 ]; then sleep 5; else sleep 25; fi
    {
      echo "== $(date -u '+%F %T') UTC, uptime $(cut -d' ' -f1 /proc/uptime) s, about $w s after the Dolby Vision output ended"
      echo "== last DVBridge lines of kodi.log"; grep -h 'DVBridge' $K | tail -8 | clean
      output_state
      echo "== kodi.bin pid: $(pidof kodi.bin)"
    } > $S/state-${w}s.txt 2>&1
    dmesg 2>&1 | tail -n 400 > $S/dmesg-${w}s.txt
    modetest_all > $S/modetest-connectors-${w}s.txt
    for f in /sys/kernel/debug/dri/*/state; do
      [ -r "$f" ] && { echo "--- $f"; cat "$f"; }
    done > $S/drm-state-${w}s.txt 2>&1
    command -v nvidia-smi >/dev/null && lim nvidia-smi -q > $S/nvidia-smi-${w}s.txt
    [ -f $R ] && tail -n 200 $K | sh $R > $S/kodi-tail-${w}s.txt
    to_flash $S after-dv-$1
  done
  rm -rf $S $S.filtered
}
# How an NVIDIA GPU is clocked and held back while it draws Dolby Vision, into $1/nvidia-smi.txt: one query
# for the performance state, the clocks (with the least, the most and the average of the samples that the
# driver keeps), the reasons that hold the clocks down and how long each has held them so far, the power
# drawn and its limits, the temperatures, and the video memory: total, used and free, and what each process
# takes of it. The timeline has only the performance state, two clocks and the memory used and total, every
# 10 s. Only where the NVIDIA driver is loaded (an image has nvidia-smi on every PC). Its first 400
# lines are kept, as of the other tails of a capture (one GPU gives about a hundred). The query is run
# at the lowest priority of the processor and of the disk and stopped after 10 s, and when it began and
# ended goes into $1/state.txt, to the millisecond in the local time of the system (with its offset from
# UTC; the lines of kodi.log that state.txt has above it show which clock Kodi writes in) and in uptime,
# so that a refresh that the video missed meanwhile can be found in Kodi's 10-s lines. Returns whether it
# was run.
nvidia_during() {
  command -v nvidia-smi >/dev/null && [ -d /sys/module/nvidia ] || return 1
  na=$(cut -d' ' -f1 /proc/uptime); ta=$(date '+%F %T.%N')
  nice -n 19 ionice -c 3 nvidia-smi -q -d PERFORMANCE,CLOCK,POWER,TEMPERATURE,MEMORY,PIDS > $1/nvidia-smi.all 2>&1 &
  np=$!
  ( sleep 10; kill $np 2>/dev/null ) >/dev/null 2>&1 &
  nw=$!
  wait $np
  nr=$?
  nb=$(cut -d' ' -f1 /proc/uptime); tb=$(date '+%F %T.%N')
  kill $nw 2>/dev/null
  head -n 400 $1/nvidia-smi.all > $1/nvidia-smi.txt
  rm -f $1/nvidia-smi.all
  nt=$(awk -v a="$na" -v b="$nb" 'BEGIN { printf "%.2f", b - a }')
  ns=""
  [ $nr -gt 128 ] && ns=", stopped after 10 s"
  echo "== nvidia-smi -q -d PERFORMANCE,CLOCK,POWER,TEMPERATURE,MEMORY,PIDS (nice 19, disk idle): from ${ta%??????} to ${tb%??????} (local time, UTC$(date +%z)), uptime $na s to $nb s, $nt s, exit status $nr$ns" >> $1/state.txt
  return 0
}
# Where amdgpu offers the Dolby Vision tunnel on a display core of DCE (Polaris, and Vega with it on, issue 20): the CRC
# that each amdgpu card that Kodi shows on computes of the output of its active CRTC, for 12 frames (about half a
# second), into $1/crc.txt. The CRC is read from debugfs crtc-N/crc/data with its default source "auto", which a
# kernel locked down still lets open; with a stream of the tunnel, amdgpu leaves its truncation to 8 bits as it is
# (linux-9910, amdgpu_dm_crc.c), so the picture does not change. A still picture gives one value frame after frame
# where the output is stable; whether it is exact is measured by the check in System > Submit Log.
crc_dce() {
  grep -qi '^[y1]' /sys/module/amdgpu/parameters/dvbridge_dce 2>/dev/null || return 0
  for c in $(kodi_cards); do
    [ "$(basename "$(readlink /sys/class/drm/$c/device/driver)")" = amdgpu ] || continue
    m=${c#card}
    # the index of the active CRTC: the CRTCs of the state are listed in the order of their index
    i=$(awk '/^crtc\[/ { k = n++ } /^[ \t]*active=1$/ { if (n) { print k; exit } }' /sys/kernel/debug/dri/$m/state 2>/dev/null)
    [ -n "$i" ] || continue
    d=/sys/kernel/debug/dri/$m/crtc-$i/crc/data
    [ -r $d ] || continue
    {
      echo "== $c, crtc-$i: CRC of the output, frame and values (red, green, blue), 12 frames, at uptime $(cut -d' ' -f1 /proc/uptime) s"
      lim head -n 12 $d
    } >> $1/crc.txt 2>&1
  done
}
# Hades: the memory of an AMD card ($1, its device in sysfs) as amdgpu tells it, each used and total in MiB: the
# video memory (vram; on an integrated card, the part of the memory that the firmware sets aside for it), the part of
# it that the processor can reach (vis_vram), and the system memory that the card has mapped for itself (gtt). Only
# the ones that are there; nothing where none is.
amd_memory() {
  local m="" k u t
  for k in vram vis_vram gtt; do
    u=$(cat $1/mem_info_${k}_used 2>/dev/null); t=$(cat $1/mem_info_${k}_total 2>/dev/null)
    case "$u" in ''|*[!0-9]*) continue ;; esac
    case "$t" in ''|*[!0-9]*) continue ;; esac
    m="$m, $k $((u / 1048576)) of $((t / 1048576)) MiB"
  done
  [ -z "$m" ] || echo "   memory used:${m#,}"
}
# The capture about 15 s into Dolby Vision ($1 = slot).
during_dv() {
  sleep 15
  S=/tmp/hades-dv-$1
  rm -rf $S $S.filtered; mkdir -p $S
  this_build > $S/build.txt
  {
    echo "== $(date -u '+%F %T') UTC, uptime $(cut -d' ' -f1 /proc/uptime) s"
    echo "== last DVBridge lines of kodi.log"; grep -h 'DVBridge' $K | tail -5 | clean
    output_state
  } > $S/state.txt 2>&1
  # (first, and on its own: 12 s go by before the rest, a little more than one 10-s line of kodi.log)
  nvidia_during $S && sleep 12
  # (Hades: what the system does for 10 s while the video plays, before the rest of the capture: perf.sh)
  sh /usr/lib/hades-diag/perf.sh 10 > $S/perf.txt 2>&1
  modetest_all > $S/modetest-connectors.txt
  for f in /sys/kernel/debug/dri/*/state; do
    [ -r "$f" ] && { echo "--- $f"; cat "$f"; }
  done > $S/drm-state.txt 2>&1
  [ -f $R ] && tail -n 400 $K | sh $R > $S/kodi-tail.txt
  # what an AMD GPU is doing while it draws Dolby Vision
  for c in /sys/class/drm/card[0-9]; do
    [ -r $c/device/gpu_busy_percent ] || continue
    {
      echo "=== ${c##*/} $(grep -m 1 PCI_ID $c/device/uevent 2>/dev/null)"
      echo "power_dpm_force_performance_level: $(cat $c/device/power_dpm_force_performance_level 2>&1)"
      echo "pp_power_profile_mode:"
      head -n 12 $c/device/pp_power_profile_mode 2>&1
      q=0
      while [ $q -lt 5 ]; do
        echo "-- reading $q at uptime $(cut -d' ' -f1 /proc/uptime) s: load $(cat $c/device/gpu_busy_percent 2>&1) %"
        for f in pp_dpm_sclk pp_dpm_fclk pp_dpm_mclk pp_dpm_socclk; do
          [ -r $c/device/$f ] && echo "   $f: $(cat $c/device/$f 2>/dev/null | tr '\n' ' ')"
        done
        for h in $c/device/hwmon/hwmon*; do
          [ -d $h ] && echo "   hwmon: core clock $(cat $h/freq1_input 2>/dev/null) Hz, temperature $(cat $h/temp1_input 2>/dev/null) mC, power $(cat $h/power1_average $h/power1_input 2>/dev/null | head -n 1) uW"
        done
        amd_memory $c/device
        sleep 1
        q=$((q + 1))
      done
    } >> $S/gpu-amd.txt 2>&1
  done
  crc_dce $S
  to_flash $S during-dv-$1
  rm -rf $S $S.filtered
}
# The first free slot of $1 (during-dv or after-dv) in this start, taken at once with a directory in RAM, so
# that a capture still running (not yet on the boot partition) keeps its slot. Prints nothing when all 6 are
# used. (What a folder of that name holds that is of another start takes no slot: it is emptied before this start
# writes there.)
take_slot() {
  k=1
  while [ $k -le 6 ]; do
    if { [ ! -e $D/$H/$1-$k ] || ! mine $H; } && mkdir /run/hades-$1-$k 2>/dev/null; then
      echo $k
      return
    fi
    k=$((k + 1))
  done
}
# What the log has when this starts is of the session before (Kodi starts after this, and with a new log):
# only what comes after that is counted.
seen=$(grep -c 'DVBridge: native Dolby Vision output started' $K 2>/dev/null)
seen=${seen:-0}
ended=$(grep -c 'DVBridge: native Dolby Vision output ended' $K 2>/dev/null)
ended=${ended:-0}
i=0
while [ $i -lt 2880 ]; do
  sleep 5
  i=$((i + 1))
  n=$(grep -c 'DVBridge: native Dolby Vision output started' $K 2>/dev/null)
  n=${n:-0}
  e=$(grep -c 'DVBridge: native Dolby Vision output ended' $K 2>/dev/null)
  e=${e:-0}
  # a new kodi.log after a Kodi restart starts counting again
  [ "$n" -lt "$seen" ] && seen=0
  [ "$e" -lt "$ended" ] && ended=0
  if [ "$e" -gt "$ended" ]; then
    ended=$e
    k=$(take_slot after-dv)
    [ -n "$k" ] && after_dv $k &
  fi
  if [ "$n" -gt "$seen" ]; then
    seen=$n
    k=$(take_slot during-dv)
    [ -n "$k" ] && during_dv $k &
  fi
done
) >/dev/null 2>&1 &
