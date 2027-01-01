# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# The virtual machine of the interface tests (sourced by gui_smoke.sh and skin_walk.sh): an image of Generic with a
# bigger storage partition, a folder of files in it, a root shell on its second serial port and Kodi on virgl
# (llvmpipe on the host, through QEMU's SDL display on a private Xvfb), with no network. One VM at a time.
# The caller sets W (the work folder) and KIT (this folder), and defines vm_fail <reason>, which does not return.
#   vm_check <image.img.gz> <kernel>       what the host needs
#   vm_disk <image.img.gz> <folder>        $W/vm.img, with the folder as /storage/pay, of 4G or of VM_DISK
#   vm_start <kernel>                      starts it; vm_stop is called on the way out of the script
#   vm_kodi_up                             0 once Kodi has written GL_RENDERER in its log (6 minutes at most)
#   vm_off_and_read <guest folder> <dir>   turns the VM off and copies a folder of its storage out of the disk
# The kernel line is the one of the entry that the image's own menus start by themselves, with the size of the screen
# and a serial console after it, in the menus of this copy too (lib/menu_line.py says why).

vm_field() { sfdisk -d vm.img | awk -v d="vm.img$1" -v f="$2" '$1 == d { for (i = 1; i <= NF; i++) if ($i ~ "^" f "=") { v = $(i+1); if ($i != f "=") v = substr($i, length(f) + 2); gsub(/[ ,]/, "", v); print v } }'; }

vm_check() {
  local t
  [ -f "$1" ] || vm_fail "no image $1"
  [ -f "$2" ] || vm_fail "no kernel $2"
  for t in qemu-system-x86_64 Xvfb sfdisk debugfs resize2fs e2fsck python3; do command -v $t > /dev/null 2>&1 || [ -x /usr/sbin/$t ] || vm_fail "missing program $t"; done
  [ -c /dev/kvm ] && [ -w /dev/kvm ] || vm_fail "no usable /dev/kvm"
  pgrep -f '^qemu-system-x86_64' > /dev/null && vm_fail "another qemu-system-x86_64 runs (one VM at a time): wait for it"
  return 0
}

VM_WORDS="video=Virtual-1:1920x1080 console=ttyS0,115200"
vm_disk() {
  local s2 n2 n2new
  rm -f vm.img p2.img qm.sock sh.sock serial.log qemu.log
  gzip -dc "$1" > vm.img || vm_fail "cannot unpack the image"
  truncate -s "${VM_DISK:-4G}" vm.img
  s2=$(vm_field 2 start); n2=$(vm_field 2 size)
  [ -n "$s2" ] || vm_fail "cannot read the partition table of the image"
  sfdisk -q --relocate gpt-bak-std vm.img
  echo ",+" | sfdisk -q -N 2 --no-reread vm.img > /dev/null 2>&1
  n2new=$(vm_field 2 size); VM_S2=$s2; VM_N2=$n2new
  VM_LINE=$(python3 -I "$KIT/../lib/menu_line.py" "$W/vm.img" add "$VM_WORDS") || vm_fail "no kernel line of the image's menus"
  # the storage: grown, with the files and a shell on the second serial port, and the first-run wizard already done
  dd if=vm.img of=p2.img bs=1M iflag=skip_bytes,count_bytes skip=$((s2 * 512)) count=$((n2 * 512)) status=none
  truncate -s $((n2new * 512)) p2.img; /usr/sbin/e2fsck -fy p2.img > /dev/null 2>&1 || true; /usr/sbin/resize2fs -f p2.img > /dev/null 2>&1
  debugfs -w -R "rm /.please_resize_me" p2.img > /dev/null 2>&1 || true
  tar -C "$2" -cf payload.tar .
  cat > autostart.sh <<'AS'
mkdir -p /storage/pay /storage/shots
tar -xf /storage/payload.tar -C /storage/pay 2>/dev/null
[ -d /storage/pay/addons ] && { mkdir -p /storage/.kodi/addons; cp -r /storage/pay/addons/. /storage/.kodi/addons/; }
d=/storage/.kodi/userdata/addon_data/service.libreelec.settings; mkdir -p $d
[ -s $d/oe_settings.xml ] || echo '<?xml version="1.0" ?><libreelec><addon_config/><settings><libreelec><wizard_completed>True</wizard_completed></libreelec></settings></libreelec>' > $d/oe_settings.xml
[ -f /storage/pay/sources.xml ] && cp /storage/pay/sources.xml /storage/.kodi/userdata/sources.xml
[ -f /storage/pay/early.sh ] && . /storage/pay/early.sh
( stty -F /dev/ttyS1 raw -echo; while true; do /bin/sh < /dev/ttyS1 > /dev/ttyS1 2>&1; done ) &
AS
  debugfs -w -R "mkdir /.config" p2.img > /dev/null 2>&1 || true
  debugfs -w -R "write payload.tar /payload.tar" p2.img > /dev/null
  debugfs -w -R "write autostart.sh /.config/autostart.sh" p2.img > /dev/null
  dd if=p2.img of=vm.img bs=1M oflag=seek_bytes seek=$((s2 * 512)) conv=notrunc status=none
  rm -f p2.img payload.tar
}

VM_XVFB=
VM_DISPLAY=
VM_PID=
vm_start() {
  local d
  for d in $(seq 98 120); do [ -e /tmp/.X11-unix/X$d ] || [ -e /tmp/.X$d-lock ] || { VM_DISPLAY=:$d; break; }; done
  [ -n "$VM_DISPLAY" ] || vm_fail "no free X display"
  setsid nohup Xvfb $VM_DISPLAY -screen 0 1920x1080x24 +extension GLX -nolisten tcp > xvfb.log 2>&1 < /dev/null &
  VM_XVFB=$!
  sleep 2
  kill -0 "$VM_XVFB" 2> /dev/null || vm_fail "Xvfb $VM_DISPLAY did not start (xvfb.log)"
  DISPLAY=$VM_DISPLAY LIBGL_ALWAYS_SOFTWARE=1 SDL_VIDEODRIVER=x11 setsid nohup qemu-system-x86_64 -enable-kvm -machine q35 -m ${GUI_MEM:-4096} -smp 4 -cpu host \
    -display sdl,gl=on -device virtio-vga-gl,xres=1920,yres=1080 -nic none \
    -audiodev none,id=snd0 -device ich9-intel-hda -device hda-duplex,audiodev=snd0 \
    -monitor unix:$W/qm.sock,server,nowait -serial file:$W/serial.log -serial unix:$W/sh.sock,server,nowait \
    -drive if=none,id=d0,file=$W/vm.img,format=raw -device virtio-blk-pci,drive=d0 \
    -kernel "$1" -append "$VM_LINE" > qemu.log 2>&1 < /dev/null &
  VM_PID=$!
  sleep 4
  kill -0 "$VM_PID" 2> /dev/null || vm_fail "QEMU did not start (qemu.log)"
}

vm_g() { python3 -I "$KIT/g.py" "$W" "$@"; }

vm_kodi_up() {
  local i
  for i in $(seq 1 72); do
    sleep 5
    kill -0 "$VM_PID" 2> /dev/null || return 1
    vm_g "grep -a -c GL_RENDERER /storage/.kodi/temp/kodi.log" 2> /dev/null | tr -d '\r' | grep -qx 1 && return 0
  done
  return 1
}

vm_monitor() {
  python3 -I - "$W" "$1" << 'PY'
import socket, sys, time
s = socket.socket(socket.AF_UNIX)
try:
    s.connect(sys.argv[1] + '/qm.sock'); s.settimeout(3); time.sleep(0.3)
    try: s.recv(65536)
    except Exception: pass
    s.sendall((sys.argv[2] + '\n').encode()); time.sleep(1)
except Exception: pass
PY
}

vm_gone() {  # <seconds>: waits for QEMU to end by itself
  local i
  for i in $(seq 1 "$1"); do kill -0 "$VM_PID" 2> /dev/null || return 0; sleep 1; done
  return 1
}

vm_off_and_read() {
  vm_g "sync; systemctl poweroff" > /dev/null 2>&1
  vm_gone 90 || { vm_g "sync" > /dev/null 2>&1; vm_monitor quit; vm_gone 10 || return 1; }
  dd if=vm.img of=p2.img bs=1M iflag=skip_bytes,count_bytes skip=$((VM_S2 * 512)) count=$((VM_N2 * 512)) status=none
  /usr/sbin/e2fsck -fy p2.img > /dev/null 2>&1 || true
  debugfs -R "rdump $1 $2" p2.img > /dev/null 2>&1
  rm -f p2.img
}

# (the QEMU and the Xvfb that this script started, by their process numbers: one that was running before is someone
# else's and stays. The VM is quit first, as its window is on that display.)
vm_stop() {
  if [ -n "$VM_PID" ] && kill -0 "$VM_PID" 2> /dev/null; then
    vm_monitor quit
    vm_gone 10 || kill "$VM_PID" 2> /dev/null
  fi
  [ -n "$VM_XVFB" ] && kill "$VM_XVFB" 2> /dev/null
  rm -f "$W/vm.img" "$W/p2.img"
  return 0
}
