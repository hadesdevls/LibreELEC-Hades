#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# LibreELEC Hades: every window and dialog of Kodi that a person can reach, in Estuary and in the Hades skin, moved
# through with the keys of a remote, in QEMU/KVM (vm.sh) against a given image.
# Usage: skin_walk.sh <image.img.gz> [<kernel file>] [<skin> ...]   (kernel: <image without .img.gz>.kernel;
#                                                                    skins: skin.estuary skin.hades)
# One VM; about 12 minutes a skin. The first skin is the reference: skin_walk_verdict.py asks that each other one opens
# what it opens, keeps the focus where it keeps it, goes back where it goes back, draws every window and brings no
# error of its own to kodi.log. The pictures of the skins side by side are for a person to look at: out/sheet-NN.jpg.
# Result of SOFTWARE rendering, not of a screen. Files: GUI_W (the work folder), its out/ kept.
# WALK_ADDONS=<folder>: its add-ons go into the storage before Kodi starts (a skin of a tree, not of the image).
# WALK_ONLY=<step>+<step>...: these steps alone, to look at a change; it says nothing of the rest.
set -uo pipefail
IMGGZ=${1:?usage: skin_walk.sh <image.img.gz> [kernel] [skin ...]}
KERNEL=${2:-${IMGGZ%.img.gz}.kernel}
shift; [ $# -gt 0 ] && shift
SKINS=${*:-skin.estuary skin.hades}
W=${GUI_W:-${HADES_REGRESS:-$HOME/hades-regress}/gui-walk}
KIT=$(cd "$(dirname "$0")" && pwd)
export LC_ALL=C PATH=$PATH:/usr/sbin:/sbin
mkdir -p "$W" && cd "$W" || exit 2
W=$(pwd)
rm -rf out; mkdir out
vm_fail() { echo "SKINWALK-VERDICT FAILED | $1"; exit 1; }
. "$KIT/vm.sh"
trap vm_stop EXIT
vm_check "$IMGGZ" "$KERNEL"
echo "# image $(basename "$IMGGZ") sha256 $(sha256sum "$IMGGZ" | cut -c1-16)... kernel $(basename "$KERNEL"), skins: $SKINS, start $(date -u +%FT%TZ)"
rm -rf pay; mkdir -p pay/media
python3 -I "$KIT/gen_clip.py" clip.avi 60 > /dev/null && python3 -I "$KIT/walk_media.py" pay/media clip.avi ||
  vm_fail "cannot make the media of the test"
cp "$KIT/walk.py" pay/walk.py
[ -z "${WALK_ADDONS:-}" ] || cp -r "$WALK_ADDONS" pay/addons || vm_fail "cannot copy $WALK_ADDONS"
source() { printf '    <source><name>%s</name><path pathversion="1">/storage/pay/media/%s/</path></source>\n' "$1" "$2"; }
{ echo '<sources>'
  echo '  <video>'; source Films movies; source Series tvshows; echo '  </video>'
  echo '  <music>'; source Songs music; echo '  </music>'
  echo '  <pictures>'; source Pictures pictures; echo '  </pictures>'
  echo '</sources>'; } > pay/sources.xml
vm_disk "$IMGGZ" pay
echo "# kernel line: $VM_LINE"
vm_start "$KERNEL"
vm_kodi_up || { cp serial.log out/; vm_fail "Kodi did not write GL_RENDERER within 6 minutes (out/serial.log)"; }
sleep 25
vm_g "kodi-send --action='RunScript(/storage/pay/walk.py,${WALK_ADDONS:+enable,}${WALK_ONLY:+only=$WALK_ONLY,}${SKINS// /,})' > /dev/null" > /dev/null
n=$(echo $SKINS | wc -w); last=; still=0
# (a step takes seconds; five minutes without a new line is a Kodi that stopped)
for i in $(seq 1 $((n * 120 + 20))); do
  sleep 15
  now=$(vm_g "wc -l < /storage/shots/walk.out; tail -n 1 /storage/shots/walk.out | grep -c '\"done\"'" 2> /dev/null | tr -d '\r' | grep -x '[0-9][0-9]*' | tr '\n' ' ')
  case "$now" in *" 1 ") break;; esac
  if [ "$now" = "$last" ]; then still=$((still + 1)); [ $still -lt 20 ] || { echo "# no new step for five minutes"; break; }; else still=0; last=$now; fi
done
vm_g "cp /storage/.kodi/temp/kodi.log /storage/shots/kodi.log; [ -f /storage/.kodi/temp/kodi.old.log ] && cp /storage/.kodi/temp/kodi.old.log /storage/shots/; ls /storage/.kodi/temp | grep -c crashlog > /storage/shots/crashes; systemctl show -p NRestarts --value kodi > /storage/shots/restarts" > /dev/null 2>&1
vm_off_and_read /shots out || vm_fail "the VM did not turn off"
python3 -I "$KIT/skin_walk_verdict.py" out/shots $SKINS
