#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Hades: edid-path.awk of hades-diag, with the image's busybox (od and awk): what the report says under each connector
# of where its EDID comes from, on the EDIDs of an LG C5 read direct (4.0.0.0, Dolby Vision v2, no DTS) and through a
# TCL sound bar (2.2.0.0, v1, DTS and DTS-HD), of an AV receiver and a TV of the linuxhw database; that collect.sh runs
# it for each EDID it keeps and that package.mk installs it. And sound-output.awk: what the report says of the sound of each
# graphics output, which tells an AV receiver on an output that is off from one that the driver does not see.
# usage: edid_path_diag_test.sh <busybox> <hades-diag folder> <c5 direct> <c5 sound bar> <receiver> <tv>
BB=$1 D=$2
fails=0
say() { $BB od -An -v -tu1 "$1" | $BB awk -f $D/scripts/edid-path.awk; }
expect() { # <what> <file> <text it must have>...
  local what=$1 f=$2 out t; shift 2
  out=$(say "$f")
  echo "$what: $out"
  for t in "$@"; do
    case "$out" in *"$t"*) ;; *) echo "FAIL: $what: no '$t'"; fails=$((fails + 1)) ;; esac
  done
}
expect "c5 direct" "$3" "hdmi address 4.0.0.0: on an input of the display itself" "dolby vision block: v2" \
  "sound: TrueHD, DD+, AC-3, PCM 8 ch"
expect "c5 through the bar" "$4" "hdmi address 2.2.0.0: through 1 device (a sound bar" "dolby vision block: v1" \
  "sound: TrueHD, DD+, DTS-HD, DTS, AC-3, PCM 8 ch"
expect "receiver" "$5" ": through 1 device"
expect "tv" "$6" ": on an input of the display itself"
case "$(say "$3")" in *DTS*) echo "FAIL: the C5 direct declares no DTS"; fails=$((fails + 1)) ;; esac
# an EDID without an extension: nothing said; one whose address is F.F.F.F or 2.0.1.0: said to say nothing
T=$(mktemp -d)
head -c 128 "$3" > $T/base.bin
[ -z "$(say $T/base.bin)" ] || { echo "FAIL: a base block alone says something"; fails=$((fails + 1)); }
for a in "255 255:hdmi address none" "32 16:says nothing of where the PC is" "33 64:through 2 devices"; do
  bytes=${a%%:*} want=${a#*:}
  { $BB od -An -v -tu1 "$3" | tr -s ' \n' '\n' | grep -v '^$'; } > $T/b.txt
  # the HDMI VSDB of the C5's EDID: its address replaced (the bytes after 3 12 0)
  python3 - "$T/b.txt" "$bytes" > $T/m.txt <<'PY'
import sys
b = [int(x) for x in open(sys.argv[1]).read().split()]
hi, lo = (int(x) for x in sys.argv[2].split())
for i in range(len(b) - 5):
    if b[i:i + 3] == [3, 12, 0]:
        b[i + 3], b[i + 4] = hi, lo
        break
print(' '.join(map(str, b)))
PY
  out=$($BB awk -f $D/scripts/edid-path.awk < $T/m.txt)
  case "$out" in *"$want"*) echo "address $bytes: $out" ;; *) echo "FAIL: address $bytes: $out"; fails=$((fails + 1)) ;; esac
done
# the sound of an output: <what it must say> <file> <connected?> <on?>
sound() {
  local want=$1 out
  out=$($BB od -An -v -tu1 "$2" | $BB awk -v output=card1-HDMI-A-1 -v status="$3" -v enabled="$4" -f $D/scripts/sound-output.awk)
  echo "sound: $out"
  [ "$out" = "card1-HDMI-A-1: $want" ] || { echo "FAIL: not '$want'"; fails=$((fails + 1)); }
}
name=$(python3 -c 'import sys; e = open(sys.argv[1], "rb").read(); print(next(e[d + 5:d + 18].split(b"\n")[0].decode().rstrip() for d in (54, 72, 90, 108) if e[d:d + 4] == b"\0\0\0\xfc"))' "$5")
sound "$name, takes sound, off" "$5" connected disabled
sound "$name, takes sound, on" "$5" connected enabled
sound "$name, takes no sound by its EDID, on" <(head -c 128 "$5") connected enabled
# (the bit of basic audio without a format, and a format without the bit)
python3 - "$5" $T <<'PY'
import sys
e = bytearray(open(sys.argv[1], 'rb').read()); x = e[128:256]; at = 4
while at < x[2]:
    if x[at] >> 5 == 1: break
    at += 1 + (x[at] & 31)
bit, fmt = bytearray(x), bytearray(x)
bit[3] |= 0x40; bit[at] = 6 << 5 | bit[at] & 31
fmt[3] &= ~0x40
none = bytearray(bit); none[3] &= ~0x40
for n, b in ('bit', bit), ('fmt', fmt), ('none', none): open(f'{sys.argv[2]}/{n}', 'wb').write(e[:128] + b)
PY
sound "$name, takes sound, on" $T/bit connected enabled
sound "$name, takes sound, on" $T/fmt connected enabled
sound "$name, takes no sound by its EDID, on" $T/none connected enabled
sound "connected, without an EDID, on" /dev/null connected enabled
sound "the driver sees nothing connected" /dev/null disconnected disabled
sound "the driver sees nothing connected (unknown)" /dev/null unknown disabled
rm -rf $T
grep -q 'awk .*-f /usr/lib/hades-diag/sound-output.awk\|^ *-v enabled=.*-f /usr/lib/hades-diag/sound-output.awk$' $D/scripts/collect.sh ||
  { echo "FAIL: collect.sh does not say the sound of the outputs"; fails=$((fails + 1)); }
grep -q 'grep -hE "Sound outputs: ' $D/scripts/collect.sh || { echo "FAIL: collect.sh does not take Kodi's lines of them"; fails=$((fails + 1)); }
grep -q 'scripts/sound-output.awk' $D/package.mk || { echo "FAIL: package.mk does not install it"; fails=$((fails + 1)); }
grep -q 'awk -f /usr/lib/hades-diag/edid-path.awk' $D/scripts/collect.sh || { echo "FAIL: collect.sh does not run it"; fails=$((fails + 1)); }
grep -q 'scripts/edid-path.awk' $D/package.mk || { echo "FAIL: package.mk does not install it"; fails=$((fails + 1)); }
grep -q 'hades-check/share.txt' $D/scripts/collect.sh || { echo "FAIL: collect.sh does not take the line to share"; fails=$((fails + 1)); }
[ $fails = 0 ] && echo "EDID-PATH-DIAG PASSED" || { echo "EDID-PATH-DIAG FAILED: $fails"; exit 1; }
