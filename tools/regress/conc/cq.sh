#!/bin/bash
# (builder) The race checks of tools/regress/conc in QEMU: Kodi built with ThreadSanitizer (tsan-kodi.sh) bound over
# the image's /usr/lib/kodi/kodi.bin, the scenarios of cq.py, and the reports of ThreadSanitizer sorted by tsan-sort.py.
#   bash cq.sh <label> <kodi.bin> [image base name]
# <label> names the run folder (q/<label>). [image base name]: target/<name>.img.gz and .kernel of the build folder's
# own build (the objects of the TSan kodi.bin are that build's); by default the newest image of target/.
# REGRESS_WORK (the runs go to $REGRESS_WORK/conc/q) and REGRESS_LE_BUILD (the build folder: its toolchain's libtsan)
# are required; REGRESS_LE_TARGET is the folder of the images (default: target/ next to the build folder).
# One VM at a time, with KVM, in its own 6 GB scope; refuses with less than 8 GB available, and waits up to 40 min for
# another VM with graphics to end. Prints the verdict lines of tsan-sort.py and CQ-DONE; exits 0 only when every
# check passed (README.md).
set -uo pipefail
label=${1:?label} KODIBIN=${2:?kodi.bin} IMG=${3:-}
HERE=$(cd "$(dirname "$0")" && pwd)
Q=${REGRESS_WORK:?REGRESS_WORK: the work folder}/conc/q
BF=${REGRESS_LE_BUILD:?REGRESS_LE_BUILD: the build folder}
TGT=${REGRESS_LE_TARGET:-$(cd "$BF/../target" && pwd)}
TC=$BF/toolchain
TSANLIB=$TC/x86_64-libreelec-linux-gnu/lib/libtsan.so.2
R=$Q/$label
DISP=${CQ_DISPLAY:-:90}
case "$Q" in /?*/conc/q) ;; *) echo "refuse $Q"; exit 1 ;; esac
case "$R" in "$Q"/?*) ;; *) echo "refuse $R"; exit 1 ;; esac
export LC_ALL=C
[ -n "$IMG" ] || IMG=$(basename "$(ls -t "$TGT"/*.img.gz | head -1)" .img.gz)
mkdir -p "$Q"
if [ ! -f "$Q/$IMG.img.gz" ]; then cp "$TGT/$IMG.img.gz" "$TGT/$IMG.kernel" "$Q/"; fi
[ "$(sha256sum < "$Q/$IMG.img.gz" | cut -d' ' -f1)" = "$(cut -d' ' -f1 "$TGT/$IMG.img.gz.sha256")" ] || { echo "image copy differs"; exit 1; }
[ -f "$KODIBIN" ] && [ -f "$TSANLIB" ] || { echo "no kodi.bin or libtsan"; exit 1; }
[ -e /dev/kvm ] || { echo "no /dev/kvm"; exit 1; }
avail=$(free -g | awk '/^Mem:/ { print $7 }')
[ "${avail:-0}" -ge 8 ] || { echo "only ${avail} GB available: wait"; exit 1; }
# another VM with graphics (another check's): waited for, up to 40 min (CQ_ALONGSIDE=1: not waited for, when the
# memory allows both)
for i in $(seq 120); do
  [ "${CQ_ALONGSIDE:-0}" = 1 ] && { gl=0; break; }
  gl=$(pgrep -fa '^([^ ]*/)?qemu-system-x86_64( |$)' | grep -c virtio-vga-gl || true)
  [ "${gl:-0}" -ge 1 ] || break
  [ "$i" = 1 ] && echo "another VM with graphics runs: waiting $(date -u +%T)"
  sleep 20
done
[ "${gl:-0}" -ge 1 ] && { echo "another VM with graphics still runs: stop"; exit 1; }
avail=$(free -g | awk '/^Mem:/ { print $7 }')
[ "${avail:-0}" -ge 8 ] || { echo "only ${avail} GB available: wait"; exit 1; }
rm -rf -- "$R"; mkdir -p "$R/out" "$R/pay/music/conc-album"; cd "$R" || exit 1
echo "== prep $(date -u +%T) image $IMG"
python3 -I "$HERE/mkmedia.py" "$R/pay/music/conc-album"
gzip -dc "$Q/$IMG.img.gz" > vm.img
truncate -s 5G vm.img
field() { sfdisk -d "$1" | awk -v d="$1$2" -v f="$3" '$1 == d { for (i = 1; i <= NF; i++) if ($i ~ "^" f "=") { v = $(i+1); if ($i != f "=") v = substr($i, length(f) + 2); gsub(/[ ,]/, "", v); print v } }'; }
start=$(field vm.img 2 start); old=$(field vm.img 2 size)
sfdisk -q --relocate gpt-bak-std vm.img
echo ",+" | sfdisk -q -N 2 --no-reread vm.img > /dev/null 2>&1
new=$(field vm.img 2 size)
dd if=vm.img of=p2.img bs=1M iflag=skip_bytes,count_bytes skip=$((start * 512)) count=$((old * 512)) status=none
truncate -s $((new * 512)) p2.img
/usr/sbin/e2fsck -fy p2.img > /dev/null 2>&1 || true
/usr/sbin/resize2fs -f p2.img > /dev/null 2>&1
debugfs -w -R "rm /.please_resize_me" p2.img > /dev/null 2>&1 || true
cat > pay/guisettings.xml << 'GS'
<settings version="2">
    <setting id="screensaver.mode"></setting>
    <setting id="filelists.showparentdiritems">false</setting>
    <setting id="musiclibrary.backgroundupdate">true</setting>
</settings>
GS
{
  echo 'mkdir -p /storage/.kodi/userdata /storage/sv /storage/tsan /storage/v'
  echo '[ -f /storage/.kodi/userdata/guisettings.xml ] || cp /storage/pay/guisettings.xml /storage/.kodi/userdata/'
  echo 'cp /storage/pay/libtsan.so.2 /storage/tsan/ 2> /dev/null'
  echo 'for i in 1 2 3 4 5; do cp /usr/share/hades/check/hades-check-sdr.mkv /storage/v/c$i.mkv; done'
  echo 'cp "/usr/share/kodi/addons/skin.estuary/extras/home-images/movie.jpg" "/storage/pay/music/conc-album/folder.jpg"'
  echo '[ -f /storage/kodi.bin ] && mount --bind /storage/kodi.bin /usr/lib/kodi/kodi.bin'
  echo '( stty -F /dev/ttyS1 raw -echo; while true; do /bin/sh < /dev/ttyS1 > /dev/ttyS1 2>&1; done ) &'
} > autostart.sh
for d in /.config /pay /pay/music /pay/music/conc-album; do debugfs -w -R "mkdir $d" p2.img > /dev/null 2>&1 || true; done
for f in guisettings.xml; do debugfs -w -R "write pay/$f /pay/$f" p2.img > /dev/null; done
for f in rpc.py loop.py hold.py sub.py; do debugfs -w -R "write $HERE/$f /pay/$f" p2.img > /dev/null; done
for f in "$R"/pay/music/conc-album/*.wav; do
  debugfs -w -R "write $f /pay/music/conc-album/$(basename "$f")" p2.img > /dev/null
done
debugfs -w -R "write $TSANLIB /pay/libtsan.so.2" p2.img > /dev/null
debugfs -w -R "write autostart.sh /.config/autostart.sh" p2.img > /dev/null
debugfs -w -R "write $KODIBIN /kodi.bin" p2.img > /dev/null
want=$(sha256sum < "$KODIBIN" | cut -d' ' -f1)
echo "kodi.bin $want"
debugfs -R "ls -l /pay/music/conc-album" p2.img 2> /dev/null | grep -c wav
dd if=p2.img of=vm.img bs=1M oflag=seek_bytes seek=$((start * 512)) conv=notrunc status=none
rm -f p2.img
bootuuid=$(blkid -p -o value -s UUID --offset $(( $(field vm.img 1 start) * 512 )) vm.img 2> /dev/null)
diskuuid=$(blkid -p -o value -s UUID --offset $((start * 512)) vm.img 2> /dev/null)
echo "== vm $(date -u +%T)"
# (the line is put in the menus of this copy, or the seal would stop the start: lib/menu_line.py)
line="boot=UUID=$bootuuid disk=UUID=$diskuuid grub_portable quiet video=Virtual-1:1920x1080 console=ttyS0,115200"
python3 -I "$HERE/../lib/menu_line.py" "$R/vm.img" set "$line" > /dev/null || exit 1
pgrep -f "Xvfb $DISP" > /dev/null || { setsid nohup Xvfb $DISP -screen 0 1920x1080x24 +extension GLX -nolisten tcp > xvfb.log 2>&1 < /dev/null & sleep 2; }
export DISPLAY=$DISP LIBGL_ALWAYS_SOFTWARE=1 SDL_VIDEODRIVER=x11
setsid nohup timeout 5400 systemd-run --user --scope -q -p MemoryMax=6G -p MemorySwapMax=0 \
  qemu-system-x86_64 -enable-kvm -machine q35 -m 4096 -smp 4 -cpu host \
  -display sdl,gl=on -device virtio-vga-gl,xres=1920,yres=1080 -nic none \
  -audiodev none,id=snd0 -device ich9-intel-hda -device hda-duplex,audiodev=snd0 \
  -monitor unix:$R/qm.sock,server,nowait \
  -serial file:$R/serial.log -serial unix:$R/sh.sock,server,nowait \
  -drive if=none,id=d0,file=$R/vm.img,format=raw -device virtio-blk-pci,drive=d0 \
  -kernel "$Q/$IMG.kernel" -append "$line" \
  > qemu.log 2>&1 < /dev/null &
sleep 5
timeout 4800 python3 -I "$HERE/cq.py" "$R" "$want" > drive.log 2>&1
rc=$?
echo "drive rc=$rc"
python3 -I - "$R/qm.sock" << 'PY'
import socket, sys, time
try:
    s = socket.socket(socket.AF_UNIX); s.connect(sys.argv[1]); s.settimeout(3); time.sleep(0.3)
    try: s.recv(65536)
    except Exception: pass
    s.sendall(b'quit\n'); time.sleep(1)
except Exception as e:
    print('monitor:', e)
PY
sleep 3
p=$(pgrep -f "file=$R/vm.img" || true); [ -n "$p" ] && kill $p 2> /dev/null
xp=$(pgrep -f "Xvfb $DISP" || true); [ -n "$xp" ] && kill $xp 2> /dev/null
# what the guest wrote: the reports of ThreadSanitizer, kodi.log, the marks of cq.py
dd if=vm.img of=p2.img bs=1M iflag=skip_bytes,count_bytes skip=$((start * 512)) count=$((new * 512)) status=none
mkdir -p out/guest
debugfs -R "rdump /tsan /sv out/guest" p2.img > /dev/null 2>&1
debugfs -R "dump /.kodi/temp/kodi.log out/guest/kodi.log" p2.img > /dev/null 2>&1
debugfs -R "dump /.kodi/temp/kodi.old.log out/guest/kodi.old.log" p2.img > /dev/null 2>&1
rm -f out/guest/tsan/libtsan.so.2 p2.img vm.img
gzip -9 out/guest/kodi*.log 2> /dev/null
python3 -I "$HERE/tsan-sort.py" "$R" > sort.txt 2>&1
sortrc=$?
cat drive.log | grep -E '^(MARK|COUNT|STEP|CHECK)' | cut -c1-240
cat sort.txt
echo "== CQ-DONE $(date -u +%T)"
exit $sortrc
