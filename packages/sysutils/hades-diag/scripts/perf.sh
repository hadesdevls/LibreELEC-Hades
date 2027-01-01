#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# Hades diagnostics: what the system does for some seconds (10 by default, the first argument), and what it is doing,
# so that a report says what the computer works, how hot it is and how fast it goes in the menus or while a video
# plays: whether Kodi plays a video at that moment (one of its threads of a player is there), the use of the processor
# by each process and by each thread of Kodi, the times each of them was woken (the context switches in which it gave
# the processor up: a thread that waits and is woken again), the whole system's context switches and interrupts, and
# the interrupts of each device; how long the processors stayed in each of their idle states (cpuidle), their clocks
# (scaling_cur_freq: the smallest, the mean and the largest), their frequency driver, governor and energy preference;
# the energy that the processor package and its parts took in those seconds (powercap, RAPL), in watts; every
# temperature, fan, power and energy of the sensors of the system (hwmon: the processor, the graphics, the drives);
# of an NVIDIA card, one query of nvidia-smi (performance state, clocks, power, temperature, use, use of its video
# decoder and encoder, fan), stopped after 10 s; of an AMD card, its use, its current clocks, its performance level and
# power profile; of an Intel one, its clocks and the time it slept (RC6); the power management of each graphics card
# (runtime PM) and the policy of PCIe's link power management (ASPM).
# Only reads, but for one thing: the driver of the sensors of the board's Nuvoton chip, which does not load by itself,
# is loaded once a boot (board_sensors() below). Prints to its standard output. Run by collect.sh (each snapshot and
# the report made on demand) and by watch-dv.sh (the capture during Dolby Vision); "sh /usr/lib/hades-diag/perf.sh 30"
# over SSH reads 30 seconds.
S=${1:-10}
case "$S" in ''|*[!0-9]*) S=10 ;; esac
[ "$S" -ge 1 ] && [ "$S" -le 600 ] || S=10
W=$(mktemp -d /tmp/hades-perf.XXXXXX) || exit 1
trap 'rm -rf "$W"' EXIT
HZ=100

kodi=
for p in /proc/[0-9]*; do
  [ "$(cat $p/comm 2>/dev/null)" = kodi.bin ] && { kodi=${p#/proc/}; break; }
done

# the state of Kodi: a player's threads are there while a file plays (VideoPlayer: the player; VideoPlayerVid:
# its video stream; CVideoPlayerAud: its sound)
state() {
  [ -n "$kodi" ] || { echo "Kodi is not running"; return; }
  local c v=0 a=0 p=0
  for c in $(cat /proc/$kodi/task/*/comm 2>/dev/null); do
    case "$c" in
      VideoPlayer) p=1 ;;
      VideoPlayerVid*|video_thread) v=1 ;;
      CVideoPlayerAud*|audio_thread) a=1 ;;
    esac
  done
  if [ $v = 1 ]; then echo "Kodi plays a video"; elif [ $a = 1 ]; then echo "Kodi plays sound without a video";
  elif [ $p = 1 ]; then echo "Kodi has a player open"; else echo "Kodi is in its menus (nothing plays)"; fi
}

# the counters, into $W/<name>.<a|b>
take() {
  local x=$1 f
  cat /proc/uptime > $W/up.$x
  # each process: pid, name, user + system time in ticks
  for f in /proc/[0-9]*/stat; do cat $f 2>/dev/null; done | awk '{
      i = index($0, " ("); j = 0; for (k = length($0); k > 0; k--) if (substr($0, k, 2) == ") ") { j = k; break }
      if (!i || !j) next
      split(substr($0, j + 2), f, " ")
      print substr($0, 1, i - 1), f[12] + f[13], substr($0, i + 2, j - i - 2)
    }' > $W/proc.$x
  # each thread of each process: its voluntary and involuntary context switches
  grep -H -E '^(voluntary|nonvoluntary)_ctxt_switches' /proc/[0-9]*/task/[0-9]*/status 2>/dev/null | awk -F'[/:]' '{
      split($0, v, ":"); n = v[length(v)] + 0
      if ($0 ~ /nonvoluntary/) inv[$3] += n; else vol[$3] += n
    } END { for (p in vol) print p, vol[p], inv[p] }' > $W/csw.$x
  # each thread of Kodi: tid, user + system ticks, voluntary and involuntary switches, name
  if [ -n "$kodi" ]; then
    for f in /proc/$kodi/task/[0-9]*; do
      t=${f##*/}
      st=$(cat $f/stat 2>/dev/null) || continue
      st=${st##*") "}
      set -- $st
      sw=$(awk '/^voluntary_ctxt_switches/ { v = $2 } /^nonvoluntary_ctxt_switches/ { n = $2 } END { print v + 0, n + 0 }' $f/status 2>/dev/null)
      echo "$t $((${12} + ${13})) $sw $(cat $f/comm 2>/dev/null | tr ' ' '_')"
    done > $W/kt.$x
  fi
  grep -E '^(cpu |ctxt|intr)' /proc/stat | awk '{ if ($1 == "cpu") print "cpu", $0; else print $1, $2 }' > $W/stat.$x
  awk 'NR > 1 { s = 0; n = 0; for (i = 2; i <= NF && $i ~ /^[0-9]+$/; i++) { s += $i; n = i } d = ""; for (i = n + 1; i <= NF; i++) d = d " " $i; print $1, s, d }' \
    /proc/interrupts > $W/irq.$x
  # idle states: name, total time (us) and entries over all processors
  for f in /sys/devices/system/cpu/cpu[0-9]*/cpuidle/state[0-9]*; do
    [ -r $f/time ] && echo "$(cat $f/name) $(cat $f/time) $(cat $f/usage)"
  done | awk '{ t[$1] += $2; u[$1] += $3 } END { for (k in t) print k, t[k], u[k] }' > $W/idle.$x
  # energy: powercap (RAPL) zones and hwmon energy counters, in microjoules
  for f in /sys/class/powercap/*/energy_uj; do
    z=${f%/energy_uj}
    [ -r $f ] && echo "powercap:${z##*/}:$(cat $z/name 2>/dev/null) $(cat $f) $(cat $z/max_energy_range_uj 2>/dev/null)"
  done > $W/energy.$x
  for f in /sys/class/hwmon/hwmon*/energy*_input; do
    [ -r $f ] && echo "hwmon:$(cat ${f%/*}/name 2>/dev/null):$(cat ${f%_input}_label 2>/dev/null || echo ${f##*/}) $(cat $f) 0"
  done >> $W/energy.$x
}

echo "== perf.sh: $S s from $(date -u '+%F %T') UTC; uptime $(cut -d' ' -f1 /proc/uptime) s; $(state)"
take a
sleep $S
take b
echo "== state at the end: $(state)"
el=$(awk 'NR == FNR { a = $1; next } { printf "%.2f", $1 - a }' $W/up.a $W/up.b)
echo "measured over $el s"

echo "== the system: processor use, context switches, interrupts (per second)"
awk -v el=$el 'NR == FNR { a[$1] = $0; next } {
    split(a[$1], x, " "); split($0, y, " ")
    if ($1 == "cpu") {
      t = 0; for (i = 3; i <= 10; i++) t += y[i] - x[i]
      idle = (y[6] - x[6]) + (y[7] - x[7])
      if (t > 0) printf "processors busy: %.1f %% of all of them (user %.1f, system %.1f, irq+softirq %.1f, iowait %.1f, steal %.1f)\n", 100 * (t - idle) / t, 100 * ((y[3] - x[3]) + (y[4] - x[4])) / t, 100 * (y[5] - x[5]) / t, 100 * ((y[8] - x[8]) + (y[9] - x[9])) / t, 100 * (y[7] - x[7]) / t, 100 * (y[10] - x[10]) / t
    } else if ($1 == "ctxt" || $1 == "intr") printf "%s: %.0f/s\n", ($1 == "ctxt" ? "context switches" : "interrupts"), ($2 - x[2]) / el
  }' $W/stat.a $W/stat.b
echo "processors: $(grep -c '^processor' /proc/cpuinfo); load average: $(cut -d' ' -f1-3 /proc/loadavg)"

echo "== processes by processor use (% of one processor; wakeups/s: voluntary context switches of all their threads)"
awk -v el=$el -v hz=$HZ '
  FILENAME ~ /proc.a$/ { a[$1] = $2; next }
  FILENAME ~ /csw.a$/ { va[$1] = $2; ia[$1] = $3; next }
  FILENAME ~ /csw.b$/ { vb[$1] = $2; ib[$1] = $3; next }
  FILENAME ~ /proc.b$/ { if ($1 in a) { n = $3; for (i = 4; i <= NF; i++) n = n " " $i; c[$1] = 100 * ($2 - a[$1]) / hz / el; nm[$1] = n } }
  END {
    for (p in c) { w = (p in va) ? (vb[p] - va[p]) / el : 0; iv = (p in ia) ? (ib[p] - ia[p]) / el : 0
      if (c[p] > 0 || w >= 1) printf "%7.2f %% %8.1f wakeups/s %7.1f preempted/s  %s (%s)\n", c[p], w, iv, nm[p], p }
  }' $W/proc.a $W/csw.a $W/csw.b $W/proc.b | sort -rn | head -25

if [ -n "$kodi" ]; then
  echo "== threads of Kodi by processor use (% of one processor, wakeups/s, preempted/s, name)"
  awk -v el=$el -v hz=$HZ 'NR == FNR { c[$1] = $2; v[$1] = $3; i[$1] = $4; next }
    ($1 in c) { u = 100 * ($2 - c[$1]) / hz / el; w = ($3 - v[$1]) / el; p = ($4 - i[$1]) / el
      if (u > 0 || w >= 0.5) printf "%7.2f %% %8.1f %7.1f  %s (%s)\n", u, w, p, $5, $1 }' $W/kt.a $W/kt.b | sort -rn | head -30
fi

echo "== interrupts by source (per second, the 12 busiest)"
awk -v el=$el 'NR == FNR { a[$1] = $2; next } ($1 in a) && $2 > a[$1] { d = ""; for (i = 3; i <= NF; i++) d = d " " $i; printf "%9.1f %s%s\n", ($2 - a[$1]) / el, $1, d }' \
  $W/irq.a $W/irq.b | sort -rn | head -12

echo "== idle states of the processors (share of all processors' time; entries per second)"
ncpu=$(grep -c '^processor' /proc/cpuinfo)
awk -v el=$el -v n=$ncpu 'NR == FNR { t[$1] = $2; u[$1] = $3; next } ($1 in t) { printf "%-10s %6.1f %%  %9.0f/s\n", $1, 100 * ($2 - t[$1]) / (el * 1000000 * n), ($3 - u[$1]) / el }' \
  $W/idle.a $W/idle.b
[ -s $W/idle.b ] || echo "(no cpuidle states)"

echo "== processor clocks (scaling_cur_freq, MHz) and frequency driver"
for f in /sys/devices/system/cpu/cpu[0-9]*/cpufreq/scaling_cur_freq; do cat $f 2>/dev/null; done | \
  awk '{ s += $1; n++; if (!mn || $1 < mn) mn = $1; if ($1 > mx) mx = $1 } END { if (n) printf "now: smallest %d, mean %d, largest %d over %d processors\n", mn / 1000, s / n / 1000, mx / 1000, n; else print "(no cpufreq)" }'
P=/sys/devices/system/cpu/cpu0/cpufreq
[ -d $P ] && echo "driver $(cat $P/scaling_driver 2>/dev/null), governor $(cat $P/scaling_governor 2>/dev/null), energy preference $(cat $P/energy_performance_preference 2>/dev/null || echo -), limits $(($(cat $P/scaling_min_freq 2>/dev/null || echo 0) / 1000))-$(($(cat $P/scaling_max_freq 2>/dev/null || echo 0) / 1000)) MHz, boost $(cat /sys/devices/system/cpu/cpufreq/boost 2>/dev/null || cat /sys/devices/system/cpu/intel_pstate/no_turbo 2>/dev/null | sed 's/^/no_turbo=/' || echo -), amd_pstate $(cat /sys/devices/system/cpu/amd_pstate/status 2>/dev/null || echo -)"

# The global ACPI profile can combine CPU and laptop policies. Report only a
# known Lenovo driver's own reading. A matching ACPI ID alone says nothing
# about profile support or the number of watts the firmware allows.
lenovo_profile() {
  local driver=$1 provider=$2 p name value
  shift 2
  if [ ! -d "/sys/module/$driver" ]; then
    for p in "$@"; do
      [ -d "$p" ] || continue
      echo "$driver not loaded (matching ACPI device present)"
      return
    done
    return 0
  fi
  for p in /sys/class/platform-profile/platform-profile-[0-9]*; do
    IFS= read -r name 2>/dev/null < "$p/name" || continue
    [ "$name" = "$provider" ] || continue
    IFS= read -r value 2>/dev/null < "$p/profile" || continue
    case "$value" in
      low-power|balanced|performance) echo "$driver reports platform profile $value"; return ;;
    esac
  done
  echo "$driver loaded, no platform profile reported"
}
lenovo_profile thinkpad_acpi thinkpad-acpi-profile \
  /sys/bus/acpi/devices/IBM0068:* /sys/bus/acpi/devices/LEN0068:* /sys/bus/acpi/devices/LEN0268:*
lenovo_profile ideapad_laptop ideapad-laptop /sys/bus/acpi/devices/VPC2004:*

echo "== energy in these seconds (watts)"
awk -v el=$el 'NR == FNR { a[$1] = $2; next } ($1 in a) { d = $2 - a[$1]; if (d < 0 && $3 > 0) d += $3; printf "%7.2f W  %s\n", d / 1000000 / el, $1 }' \
  $W/energy.a $W/energy.b
[ -s $W/energy.b ] || echo "(no energy counters)"

# the sensors of the board (its fans and temperatures): most boards of ASUS, MSI and ASRock have a Super-I/O chip of
# Nuvoton, whose driver (nct6775) no device makes load by itself, as the ITE chips of Gigabyte do theirs (it87, by
# DMI). It is loaded once a boot, and only on a desktop board of those makers: to find the chip the driver writes to
# the configuration ports of the Super-I/O (0x2e, 0x4e), where a laptop or a mini PC may have its embedded
# controller instead; on an ASUS board of its list it reads through ASUS' WMI. A board without such a chip lets the
# driver go (no device): nothing else changes.
board_sensors() {
  local mark=/run/hades-diag-nct6775 vendor chassis
  [ -e $mark ] && return
  touch $mark 2>/dev/null || return
  [ -d /sys/module/nct6775 ] && return
  vendor=$(cat /sys/class/dmi/id/board_vendor 2>/dev/null)
  chassis=$(cat /sys/class/dmi/id/chassis_type 2>/dev/null)
  case "$chassis" in 3|4|5|6|7|15|16) ;; *) return ;; esac
  case "$vendor" in
    ASUSTeK*|"Micro-Star"*|ASRock*) modprobe -q nct6775 2>/dev/null ;;
  esac
}
board_sensors

echo "== sensors (hwmon): temperatures (C), fans (RPM), power (W)"
[ -d /sys/module/nct6775 ] && echo "(the board's Nuvoton sensors: nct6775 is loaded)"
for h in /sys/class/hwmon/hwmon*; do
  n=$(cat $h/name 2>/dev/null)
  for f in $h/temp*_input $h/fan*_input $h/power*_input $h/power*_average; do
    [ -r $f ] || continue
    v=$(cat $f 2>/dev/null) || continue
    l=$(cat ${f%_*}_label 2>/dev/null || echo ${f##*/})
    case "$f" in
      */temp*) echo "$n $l: $((v / 1000)).$(( (v % 1000) / 100 )) C" ;;
      */fan*) echo "$n $l: $v RPM" ;;
      *) echo "$n $l: $((v / 1000000)).$(( (v % 1000000) / 10000 )) W" ;;
    esac
  done
done
for z in /sys/class/thermal/thermal_zone*; do
  [ -r $z/temp ] && echo "thermal zone $(cat $z/type 2>/dev/null): $(( $(cat $z/temp) / 1000 )) C"
done 2>/dev/null

echo "== graphics cards"
nv=
for d in /sys/bus/pci/devices/*; do
  case "$(cat $d/class 2>/dev/null)" in 0x03*) ;; *) continue ;; esac
  drv=$(basename "$(readlink $d/driver 2>/dev/null)" 2>/dev/null)
  echo "-- ${d##*/} $(cat $d/vendor):$(cat $d/device) driver ${drv:-none}; runtime PM $(cat $d/power/control 2>/dev/null)/$(cat $d/power/runtime_status 2>/dev/null); PCIe $(cat $d/current_link_speed 2>/dev/null) x$(cat $d/current_link_width 2>/dev/null) of $(cat $d/max_link_speed 2>/dev/null) x$(cat $d/max_link_width 2>/dev/null)"
  case "$drv" in
    amdgpu)
      echo "use $(cat $d/gpu_busy_percent 2>/dev/null) %, memory use $(cat $d/mem_busy_percent 2>/dev/null) %, level $(cat $d/power_dpm_force_performance_level 2>/dev/null)"
      echo "core clock $(grep '\*' $d/pp_dpm_sclk 2>/dev/null | tr -s ' ' | tr '\n' ' ')| memory clock $(grep '\*' $d/pp_dpm_mclk 2>/dev/null | tr -s ' ' | tr '\n' ' ')"
      echo "power profile: $(grep '\*' $d/pp_power_profile_mode 2>/dev/null | tr -s ' ' | head -1)"
      ;;
    i915|xe)
      for g in $d/drm/card*/gt_act_freq_mhz $d/drm/card*/gt_cur_freq_mhz $d/drm/card*/gt/gt*/rps_act_freq_mhz $d/drm/card*/gt/gt*/rc6_residency_ms $d/tile*/gt*/freq0/act_freq $d/tile*/gt*/gtidle/idle_residency_ms; do
        [ -r $g ] && echo "${g#$d/}: $(cat $g)"
      done
      ;;
    nvidia)
      # (one query for all the NVIDIA cards, at the first of them)
      [ -z "$nv" ] || continue
      nv=1
      if command -v nvidia-smi > /dev/null && [ -d /sys/module/nvidia ]; then
        nice -n 19 ionice -c 3 nvidia-smi --query-gpu=pci.bus_id,pstate,clocks.gr,clocks.mem,clocks.video,power.draw,power.limit,temperature.gpu,utilization.gpu,utilization.memory,utilization.decoder,utilization.encoder,fan.speed,clocks_event_reasons.active --format=csv > $W/nvsmi 2>&1 &
        np=$!
        ( sleep 10; kill $np 2>/dev/null ) > /dev/null 2>&1 &
        wait $np 2>/dev/null
        cat $W/nvsmi 2>/dev/null
      else
        echo "(nvidia-smi is not there, or the driver is not loaded)"
      fi
      ;;
  esac
done
echo "== PCIe link power management (ASPM): policy $(cat /sys/module/pcie_aspm/parameters/policy 2>/dev/null)"
echo "== end $(date -u '+%T')"
