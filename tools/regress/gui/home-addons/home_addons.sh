#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# LibreELEC Hades: the lists of add-ons in the sections of Home and on its first page, and the search in several
# add-ons, with made-up add-ons that behave well or badly (addon/, and shelves/ with its catalogues of films and
# series), driven with the keys of a remote in QEMU/KVM (vm.sh) against a given image.
# Usage: home_addons.sh <image.img.gz> [<kernel file>]        (kernel: <image without .img.gz>.kernel)
# The first page has one folder at a time in the older of its two shapes, and most of this is looked at there.
# One VM, no network; about 13 minutes. Files: GUI_W (the work folder), its out/ kept: result.txt, the pictures and the
# logs. The add-ons, the script and the plain search page of this folder are never part of an image.
# HOME_KODI=<folder>: its kodi.bin and its share/ go over the ones of the image (a tree that has no image yet).
# HOME_SKIN=<folder>: the skin of a tree, assembled, instead of the one of the image.
# HOME_PARTS="folders trouble ...": these parts alone, to look at a change; it says nothing of the rest.
set -uo pipefail
IMGGZ=${1:?usage: home_addons.sh <image.img.gz> [kernel]}
KERNEL=${2:-${IMGGZ%.img.gz}.kernel}
W=${GUI_W:-${HADES_REGRESS:-$HOME/hades-regress}/gui-home-addons}
HERE=$(cd "$(dirname "$0")" && pwd)
KIT=$(cd "$HERE/.." && pwd)
PARTS=${HOME_PARTS:-film folders hostile trouble asks search rows first}
export LC_ALL=C PATH=$PATH:/usr/sbin:/sbin
mkdir -p "$W" && cd "$W" || exit 2
W=$(pwd)
rm -rf out; mkdir out
vm_fail() { echo "HOMEADDONS-VERDICT FAILED | $1"; exit 1; }
. "$KIT/vm.sh"
trap vm_stop EXIT
vm_check "$IMGGZ" "$KERNEL"
echo "# image $(basename "$IMGGZ") sha256 $(sha256sum "$IMGGZ" | cut -c1-16)... kernel $(basename "$KERNEL"), start $(date -u +%FT%TZ)"
rm -rf pay; mkdir -p pay/addons pay/share/addons/skin.hades/xml
cp -r "$HERE/addon" pay/addons/plugin.video.hades.catalog
cp -r "$HERE/addon" pay/addons/plugin.video.hades.other
sed -i 's/plugin\.video\.hades\.catalog/plugin.video.hades.other/; s/\[B\]Test\[\/B\] Catalogue/Other Catalogue/' \
  pay/addons/plugin.video.hades.other/addon.xml
cp -r "$HERE/shelves" pay/addons/plugin.video.hades.shelves
cp -r "$HERE/asks" pay/addons/script.hades.asks
python3 -I "$HERE/shelves/make_art.py" pay/addons/plugin.video.hades.shelves \
  "$HERE/../../../../packages/mediacenter/kodi/brand/src/Jost-VariableFont_wght.ttf" &&
  python3 -I "$KIT/gen_clip.py" pay/addons/plugin.video.hades.shelves/clip.avi 66 > /dev/null || vm_fail "cannot make the pictures"
if [ -n "${HOME_KODI:-}" ]; then
  cp "$HOME_KODI/kodi.bin" pay/kodi.bin && cp -r "$HOME_KODI/share/." pay/share/ || vm_fail "cannot copy $HOME_KODI"
  echo "# Kodi $(sha256sum pay/kodi.bin | cut -c1-16)... over the one of the image"
fi
[ -z "${HOME_SKIN:-}" ] || cp -r "$HOME_SKIN/." pay/share/addons/skin.hades/ || vm_fail "cannot copy $HOME_SKIN"
cp "$HERE/guest.py" pay/guest.py
mkdir -p pay/page; cp "$HERE"/skin/*.xml pay/page/
# Before Kodi: what goes over the image, the plain search page where the skin has none, and the skin itself.
cat > pay/early.sh << 'EARLY'
K=/usr/share/kodi; P=/storage/pay
[ -f $P/kodi.bin ] && mount -o bind $P/kodi.bin /usr/lib/kodi/kodi.bin
[ -f $K/addons/skin.hades/xml/HadesSearch.xml ] || [ -f $P/share/addons/skin.hades/xml/HadesSearch.xml ] ||
  cp $P/page/*.xml $P/share/addons/skin.hades/xml/
# (an image from before the skin does not count it among the add-ons of the system, so Kodi would leave it off)
M=system/addon-manifest.xml
if [ -f $P/share/addons/skin.hades/addon.xml ] && ! grep -q '>skin\.hades<' $K/$M && [ ! -f $P/share/$M ]; then
  mkdir -p $P/share/system
  sed 's|</addons>|  <addon optional="true">skin.hades</addon>\n</addons>|' $K/$M > $P/share/$M
fi
mount -t overlay overlay -o lowerdir=$P/share:$K $K
mkdir -p /storage/.kodi/userdata
[ -f /storage/.kodi/userdata/guisettings.xml ] ||
  echo '<settings version="2"><setting id="lookandfeel.skin">skin.hades</setting></settings>' > /storage/.kodi/userdata/guisettings.xml
EARLY
vm_disk "$IMGGZ" pay
echo "# kernel line: $VM_LINE"
vm_start "$KERNEL"
vm_kodi_up || { cp serial.log out/; vm_fail "Kodi did not write GL_RENDERER within 6 minutes (out/serial.log)"; }
sleep 25
guest() { # <seconds> <parts>: until its last line is there
  local i
  vm_g "nohup python3 /storage/pay/guest.py $2 >> /storage/shots/result.txt 2>&1 < /dev/null & echo started" > /dev/null
  for i in $(seq 1 $(($1 / 5))); do
    sleep 5
    vm_g "pgrep -f guest.py > /dev/null && echo runs || echo ended" 2> /dev/null | tr -d '\r' | grep -qx ended && break
  done
  vm_g "grep -c '^HOME-ADDONS $2: ' /storage/shots/result.txt" 2> /dev/null | tr -d '\r' | grep -qx 1 && return 0
  echo "# no result of: $2"
  return 1
}
again() { # <number of the log that is kept>: Kodi starts again, and nothing of what ran before counts
  vm_g "rm -f /storage/.kodi/temp/plugin.video.hades.*.log; cp /storage/.kodi/temp/kodi.log /storage/shots/kodi-$1.log; old=\$(pidof kodi.bin); systemctl restart --no-block kodi; for i in \$(seq 40); do sleep 1; [ -d /proc/\$old ] || break; done" > /dev/null
}
if ! guest 180 setup || ! guest 1300 "$PARTS"; then
  echo "# The earlier part did not finish. Skipping the restart that depends on its Home entries."
elif [ -z "${HOME_PARTS:-}" ]; then
  again 1; guest 120 waits; again 2; guest 400 started
fi
vm_g "cp /storage/.kodi/temp/*.log /storage/shots/; ls /storage/.kodi/temp | grep -c crashlog > /storage/shots/crashes; cp /storage/.kodi/userdata/hades-home.txt /storage/shots/" > /dev/null
vm_off_and_read /shots out || vm_fail "the VM did not turn off"
mv out/shots/* out/; rmdir out/shots
cat out/result.txt
bad=$(grep -c '^FAIL ' out/result.txt)
done=$(grep -c '^HOME-ADDONS ' out/result.txt)
want=$([ -z "${HOME_PARTS:-}" ] && echo 4 || echo 2)
[ "$(cat out/crashes)" = 0 ] || vm_fail "Kodi crashed"
[ "$bad" = 0 ] && [ "$done" = "$want" ] && ! grep -q '^Traceback' out/result.txt ||
  vm_fail "$bad checks failed, $done of $want parts to the end"
echo "HOMEADDONS-VERDICT OK | $(grep -c '^ok ' out/result.txt) checks"
