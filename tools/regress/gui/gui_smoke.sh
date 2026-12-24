#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# LibreELEC Hades: GUI smoke tests of Kodi in QEMU/KVM (virgl on a private Xvfb, llvmpipe), against a given image.
# Usage: gui_smoke.sh <image.img.gz> [<kernel file>]      (the kernel file defaults to <image without .img.gz>.kernel)
# One VM at a time (it refuses to start while any other qemu-system-x86_64 runs). About 4 minutes.
# Result of SOFTWARE rendering (llvmpipe), not of hardware: it proves that Kodi starts and its GUI works, not the picture
# on a screen. What it checks (one GUISMOKE-ITEM line each, the verdict is counted from them):
#   boot         the guest comes up and Kodi writes GL_RENDERER (the log says virgl/llvmpipe)
#   home/settings/systemsettings  the window is active after ActivateWindow, and a screenshot of each is not blank
#   playback     a 30 s MJPEG clip (software decoded) plays: Player.HasVideo, the time advances, the decoder is named
#   info         Action(PlayerProcessInfo) opens the player information page during the playback
#   power menu   the shutdown menu opens and every entry has a non-empty label (a $LOCALIZE that does not resolve is blank)
#   no crash     kodi.log has no crash/abort line; the number of ERROR lines is reported (informative)
# The static partner of the blank-label check is skin_localize_check.py (every $LOCALIZE of the skin against the strings).
# The machine and its kernel line (the menus' own, which the seal lets go on) are vm.sh's. Files: GUI_W, the work folder.
set -uo pipefail
IMGGZ=${1:?usage: gui_smoke.sh <image.img.gz> [kernel]}
KERNEL=${2:-${IMGGZ%.img.gz}.kernel}
W=${GUI_W:-${HADES_REGRESS:-$HOME/hades-regress}/gui}
KIT=$(cd "$(dirname "$0")" && pwd)
export LC_ALL=C PATH=$PATH:/usr/sbin:/sbin
mkdir -p "$W/out" && cd "$W" || exit 2
W=$(pwd)
L=$W/gui-smoke.log
: > "$L"
log() { echo "$*" | tee -a "$L"; }
vm_fail() { log "GUISMOKE-ITEM boot: NOT-RUN | $1"; log "GUISMOKE-DONE 0 passed, 0 failed, 1 not run"; log "GUISMOKE-VERDICT FAILED"; exit 1; }
. "$KIT/vm.sh"
trap vm_stop EXIT
vm_check "$IMGGZ" "$KERNEL"
log "# image $(basename "$IMGGZ") sha256 $(sha256sum "$IMGGZ" | cut -c1-16)... kernel $(basename "$KERNEL") start $(date -u +%FT%TZ)"

# --- the guest disk, the payload in it
python3 -I "$KIT/gen_clip.py" clip.avi 30 > /dev/null || vm_fail "cannot make the test clip"
rm -rf pay; mkdir pay; cp clip.avi pay/clip.avi; cp "$KIT/smoke.py" pay/smoke.py
# GUI_SKIN=<a skin.estuary folder>: that skin goes in as a newer add-on (version 4.1.99), to test a tree's own skin
if [ -n "${GUI_SKIN:-}" ]; then
  mkdir -p pay/addons; cp -r "$GUI_SKIN" pay/addons/skin.estuary; rm -rf pay/addons/skin.estuary/.git
  sed -i -E 's/<addon id="skin.estuary" version="[0-9.]+"/<addon id="skin.estuary" version="4.1.99"/' pay/addons/skin.estuary/addon.xml
  grep -q 'version="4.1.99"' pay/addons/skin.estuary/addon.xml || vm_fail "GUI_SKIN: the version of the skin could not be raised"
  log "# skin from $GUI_SKIN"
fi
vm_disk "$IMGGZ" pay
log "# kernel line: $VM_LINE"

# --- start the VM
vm_start "$KERNEL"
G=vm_g
vm_kodi_up || { cp serial.log out/serial.log 2> /dev/null; vm_fail "Kodi did not write GL_RENDERER within 6 min (out/serial.log)"; }
sleep 20
R=$($G "grep -a GL_RENDERER /storage/.kodi/temp/kodi.log | head -n 1 | cut -c1-160" | tr -d '\r' | grep -a GL_RENDERER)
log "GUISMOKE-ITEM boot: PASSED | $R"

# --- the tests inside Kodi (smoke.py writes /storage/smoke.out, one SMOKE-ITEM line each)
$G "rm -f /storage/smoke.out; kodi-send --action='RunScript(/storage/pay/smoke.py)' > /dev/null"
for i in $(seq 1 60); do
  sleep 5
  $G "grep -a -c '^SMOKE-DONE' /storage/smoke.out 2>/dev/null" | tr -d '\r' | grep -qx 1 && break
done
rm -rf out; mkdir -p out
vm_g -t 120 -get /storage/smoke.out out/smoke.out | tee -a "$L" > /dev/null
# kodi.log is summarised in the guest (a 100 KB+ log over the serial line is not worth it)
$G "grep -a -c -E 'Segmentation fault|terminate called|Unhandled exception|CRASH|Assertion .* failed' /storage/.kodi/temp/kodi.log; grep -a -c -E ' (ERROR|error) <' /storage/.kodi/temp/kodi.log; wc -l < /storage/.kodi/temp/kodi.log; grep -a -E 'Segmentation fault|terminate called|Unhandled exception|CRASH|Assertion .* failed' /storage/.kodi/temp/kodi.log | head -n 3 | cut -c1-200" | sed 's/[^[:print:]]//g' | grep -a -E '^[0-9]+$|^[0-9]{4}-' > out/kodi-summary.txt
shots=$(grep -a -o 'SMOKE-SHOT [a-z_0-9]*' out/smoke.out 2> /dev/null | cut -d' ' -f2)
for s in $shots; do vm_g -t 600 -get /storage/shots/$s.png out/$s.png | tee -a "$L"; done
# --- the verdict, counted from the lines (nothing is passed by default)
python3 -I "$KIT/gui_smoke_verdict.py" out >> "$L"
rc=$?
tail -n 2 "$L"
exit $rc
