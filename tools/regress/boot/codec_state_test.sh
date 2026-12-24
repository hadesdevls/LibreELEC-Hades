#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Host test of what the diagnostics say of the sound (packages/sysutils/hades-diag/scripts): the block "alsa: codecs and
# streams" of collect.sh with its codec-state.awk, on a /proc and a /sys of files, written as sound/hda/common/proc.c and
# sound/core/pcm.c of the kernel write them. A PC with a graphics card that sleeps after a pause and an analog codec: the
# state of each node that a lost sound shows in, whether each codec slept before it was read (to read it wakes it, as
# the awk of the test does here) and how each open stream is set up. The busybox of the image runs them.
#
# Usage: codec_state_test.sh <busybox> <codec-state.awk> <collect.sh>
# Then each of its mutations must fail at least one check. Exit 0 when every check passes and every mutation is caught,
# 1 otherwise, 2 when the test could not run.
set -u
BBI=${1:-}; AWK=${2:-}; C=${3:-}
[ -x "$BBI" ] && [ -f "$AWK" ] && [ -f "$C" ] || { echo "usage: $0 <busybox> <codec-state.awk> <collect.sh>"; exit 2; }
T=$(mktemp -d); trap 'rm -rf -- "$T"' EXIT
R=$T/root A=$T/root/proc/asound
mkdir -p "$T/bb"
for a in $("$BBI" --list); do ln -s "$BBI" "$T/bb/$a"; done
rm -f "$T/bb/awk"
cat > "$T/bb/awk" <<W
#!$T/bb/sh
for f in $R/sys/bus/hdaudio/devices/*/power/runtime_status; do echo active > \$f; done
exec $BBI awk "\$@"
W
chmod +x "$T/bb/awk"
FAILS=0 MISSED=0
check() { if [ "$2" = 0 ]; then echo "  ok   $1"; else echo "  FAIL $1"; FAILS=$((FAILS + 1)); fi; }

system() {
  local d
  rm -rf "$R"
  mkdir -p "$A/card0/pcm3p/sub0" "$A/card0/pcm7p/sub0" "$A/card1/pcm0p/sub0" "$A/card1/pcm0c/sub0" "$A/card2" \
    "$R/sys/module/snd_hda_intel/parameters"
  echo 1 > "$R/sys/module/snd_hda_intel/parameters/power_save"
  for d in hdaudioC0D0:suspended hdaudioC1D2:active; do
    mkdir -p "$R/sys/bus/hdaudio/devices/${d%:*}/power"
    echo "${d#*:}" > "$R/sys/bus/hdaudio/devices/${d%:*}/power/runtime_status"
  done
  cat > "$A/card0/codec#0" <<'P'
Codec: Nvidia GPU a5 HDMI/DP
Address: 0
AFG Function Id: 0x1 (unsol 0)
Vendor Id: 0x10de00a5
Subsystem Id: 0x10438a5b
Revision Id: 0x100100
No Modem Function Group found
Default PCM:
    rates [0x0]:
    bits [0x0]:
    formats [0x0]:
Default Amp-In caps: N/A
Default Amp-Out caps: N/A
State of AFG node 0x01:
  Power states:  D0 D1 D2 D3 CLKSTOP EPSS
  Power: setting=D0, actual=D0, Clock-stop-OK
GPIO: io=0, o=0, i=0, unsolicited=0, wake=0
Node 0x04 [Pin Complex] wcaps 0x407381: 8-Channels Digital CP
  Control: name="HDMI/DP,pcm=3 Jack", index=0, device=0
  Pincap 0x09000094: OUT Detect HBR HDMI DP
  Pin Default 0x185600f0: [Jack] Digital Out at Int HDMI
    Conn = Digital, Color = Unknown
    DefAssociation = 0xf, Sequence = 0x0
  Pin-ctls: 0x00:
  Unsolicited: tag=00, enabled=0
  Power states:  D0 D3
  Power: setting=D0, actual=D3
  Devices: 4
    *Dev 00: PD = 1, ELDV = 1, IA = 1, Connections [ 0x08* 0x09 0x0a 0x0b ]
     Dev 01: PD = 0, ELDV = 0, IA = 0, Connections [ 0x08* 0x09 0x0a 0x0b ]
  Connection: 4
     0x08 0x09* 0x0a 0x0b
  In-driver Connection: 4
     0x08 0x09 0x0a 0x0b
Node 0x08 [Audio Output] wcaps 0x62b1: 8-Channels Digital Stripe
  Control: name="IEC958 Playback Con Mask", index=0, device=0
  Device: name="HDMI 0", type="HDMI", device=3
  Converter: stream=0, channel=0
  Digital: Enabled Non-Audio
  Digital category: 0x0
  IEC Coding Type: 0x0
  PCM:
    rates [0x7f0]: 32000 44100 48000 88200 96000 176400 192000
    bits [0xe]: 16 20 24
    formats [0x5]: PCM AC3
  Unsolicited: tag=00, enabled=0
  Power states:  D0 D3
  Power: setting=D3, actual=D3
Node 0x0c [Beep Generator Widget] wcaps 0x700000: Mono
  Amp-Out caps: ofs=0x03, nsteps=0x03, stepsize=0x17, mute=1
P
  cat > "$A/card1/codec#2" <<'P'
Codec: Realtek ALC1220
Address: 2
Default PCM:
    rates [0x5f0]: 32000 44100 48000 88200 96000 192000
State of AFG node 0x01:
  Power states:  D0 D1 D2 D3 D3cold CLKSTOP EPSS
  Power: setting=D0, actual=D0
GPIO: io=8, o=0, i=0, unsolicited=1, wake=0
Node 0x02 [Audio Output] wcaps 0x41d: Stereo Amp-Out
  Device: name="ALC1220 Analog", type="Audio", device=0
  Converter: stream=5, channel=0
  Power states:  D0 D1 D2 D3 EPSS
  Power: setting=D0, actual=D0
Node 0x06 [Audio Output] wcaps 0x611: Stereo Digital
  Converter: stream=5, channel=0
  Digital:
  Digital category: 0x0
P
  echo closed | tee "$A/card0/pcm7p/sub0/hw_params" "$A/card0/pcm7p/sub0/status" > "$A/card1/pcm0c/sub0/hw_params"
  printf 'state: PAUSED\nowner_pid   : 961\n' > "$A/card0/pcm3p/sub0/status"
  printf '%s\n' 'access: MMAP_INTERLEAVED' 'format: S16_LE' 'subformat: STD' 'channels: 8' 'rate: 192000 (192000/1)' \
    'period_size: 1024' 'buffer_size: 8192' > "$A/card0/pcm3p/sub0/hw_params"
  printf 'state: OPEN\n' > "$A/card1/pcm0p/sub0/status"
  echo 'no setup' > "$A/card1/pcm0p/sub0/hw_params"
}

run() { # run <codec-state.awk> <collect.sh>
  {
    echo 'lim() { "$@" 2>&1; }'
    awk '/^  echo "== alsa: codecs and streams"$/ { on = 1 } /^  echo "== journal warnings/ { on = 0 } on' "$2" |
      sed "s|/proc/asound|$A|g; s|/sys/|$R/sys/|g; s|/usr/lib/hades-diag/codec-state.awk|$1|g"
  } > "$T/block.sh"
  env -i PATH="$T/bb" "$T/bb/sh" "$T/block.sh" 2>&1 | sed "s|$R||g" > "$T/out"
}
# what the block says of one codec
codec() { awk -v at="--- /proc/asound/$1: " '/^--- / { on = index($0, at) == 1; next } on' "$T/out"; }

cases() {
  system
  run "$1" "$2"
  codec 'card0/codec#0' > "$T/hdmi"
  diff "$T/hdmi" - > "$T/diff" <<'P'
Codec: Nvidia GPU a5 HDMI/DP
State of AFG node 0x01:
  Power: setting=D0, actual=D0, Clock-stop-OK
Node 0x04 [Pin Complex] wcaps 0x407381: 8-Channels Digital CP
  Pin-ctls: 0x00:
  Power: setting=D0, actual=D3
  Connection: 4
     0x08 0x09* 0x0a 0x0b
  In-driver Connection: 4
     0x08 0x09 0x0a 0x0b
Node 0x08 [Audio Output] wcaps 0x62b1: 8-Channels Digital Stripe
  Device: name="HDMI 0", type="HDMI", device=3
  Converter: stream=0, channel=0
  Digital: Enabled Non-Audio
  IEC Coding Type: 0x0
  Power: setting=D3, actual=D3
P
  check "1 a graphics card: its pin, off and with another converter, and the converter that lost its stream, each under its node" $?
  codec 'card1/codec#2' | grep -qx '  Converter: stream=5, channel=0' && codec 'card1/codec#2' | grep -q '^Node 0x02 ' &&
    codec 'card1/codec#2' | grep -qx '  Digital:'
  check "2 an analog codec too, and its digital output with nothing on" $?
  grep -qxF -e '--- /proc/asound/card0/codec#0: runtime_status=suspended' "$T/out" &&
    grep -qxF -e '--- /proc/asound/card1/codec#2: runtime_status=active' "$T/out" && grep -qx 'power_save=1' "$T/out"
  check "3 whether each codec slept, from before it was read" $?
  grep -qxF -e '--- /proc/asound/card0/pcm3p/sub0/status: state: PAUSED' "$T/out" &&
    grep -qxF -e '--- /proc/asound/card0/pcm3p/sub0/hw_params: access: MMAP_INTERLEAVED format: S16_LE subformat: STD channels: 8 rate: 192000 (192000/1) period_size: 1024 buffer_size: 8192 ' "$T/out"
  check "4 the stream that is open, and how it is set up" $?
  [ "$(grep -c '/hw_params: ' "$T/out")" = 2 ] && grep -qxF -e '--- /proc/asound/card1/pcm0p/sub0/hw_params: no setup ' "$T/out"
  check "5 one that is open and not set up, and none that is closed" $?
  ! grep -q 'No such\|cannot\|\*' <(grep -v '0x0' "$T/out") && ! grep -q 'card2' "$T/out"
  check "6 a card without a codec: no line, and no error" $?
}

cases "$AWK" "$C"
TREE=$FAILS
mutation() { # mutation <n> <what> <sed> <awk|collect>
  local a=$AWK c=$C src=$AWK
  [ "$4" = awk ] && a=$T/mutant || { c=$T/mutant; src=$C; }
  sed "$3" "$src" > "$T/mutant"
  if cmp -s "$T/mutant" "$src"; then echo "mutation M$1 ($2): its text is no longer in the script: write it again"; MISSED=$((MISSED + 1)); return; fi
  FAILS=0
  cases "$a" "$c" > /dev/null
  if [ $FAILS -gt 0 ]; then echo "mutation M$1 ($2) caught: $FAILS check(s) failed"
  else echo "mutation M$1 ($2) NOT caught"; MISSED=$((MISSED + 1)); fi
}
mutation 1 "the converters left out" 's/|Converter|/|/' awk
mutation 2 "the node of a line not said" 's/^  if (node != "") print node$/  if (0) print node/' awk
mutation 3 "the list of a connection left out" 's/^  list = .*$/  list = 0/' awk
mutation 4 "the displays of a DisplayPort hub taken for a connection" 's/^  list = .*$/  list = 1/' awk
mutation 5 "asked whether it slept once it is awake" 's/^    n=\${c#\*\/card}$/    n=${c#*\/card}; awk 1 "$c" > \/dev\/null/' collect
mutation 6 "the streams that are closed said too" 's/^    \[ "\$h" = "closed " \] || echo/    echo/' collect

if [ "$TREE" = 0 ] && [ "$MISSED" = 0 ]; then echo "CODECS PASSED"; exit 0; fi
echo "CODECS FAILED: $TREE check(s) failed, $MISSED mutation(s) not caught"
exit 1
