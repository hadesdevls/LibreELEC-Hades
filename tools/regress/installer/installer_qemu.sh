#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# installer_qemu.sh <build> [d1|tools|move]: the installer for Linux of the tree (tools/hades-installer-linux) in QEMU, against
# the image of a build (<build> = the path of its files without the extension: <build>.img.gz, .kernel and .tar). No
# disk of this PC is touched: the drives are files in the work folder. With d1, D1 alone (below): it needs nothing but
# the image, and is what the image of a build has to pass. With tools, T alone; with move, M alone.
#   A  LibreELEC Hades started from a virtual disk (virtio, the disk of the system), with a second one (virtio) that
#      holds the installer, the image and the update file, and an empty USB drive of 4 GiB (usb-storage on an EHCI
#      controller: on qemu-xhci, the OVMF_CODE_4M of Ubuntu 26.04 answered "Not Found" for the same drive). The
#      installer, in it: the list of the drives; a write refused to the disk of the system and to that of the image; one
#      cancelled by a wrong name; the write to the USB drive, and what it holds read back in the system, with the caches
#      dropped, against the image (ids_check.py, which does not share code with the installers: the drive has
#      identifiers of its own, the GUIDs of its GPT, the serial number of its boot partition and the UUID of its
#      storage, where the image has its own, and differs from the image in nothing else); an update of the drive that
#      has never started (no room yet: refused, with why; it mounts the storage to see its room, which changes its
#      superblock, so the drive is compared before it). Automount is off in this start, so that nothing but the
#      installer touches the drive. Then, on this side: e2fsck finds its storage clean. A copy of it is kept for D.
#   B  the USB drive started alone, by the UEFI firmware (OVMF, its variables in the work folder): its first start
#      makes the storage as large as the drive and restarts (QEMU ends there, -no-reboot). Then, on this side: the
#      partition and the file system of the storage fill the drive.
#   C  LibreELEC Hades from the virtual disk again, with the USB drive mounted by LibreELEC as any drive plugged in: an
#      update refused to the disk of the system; the update of the USB drive (the file in its folder of updates, read
#      back, and seen as the update by the client of the system, hades_update.placed()); the image written again over
#      the mounted drive, in Spanish, with the diagnostics on (--diagnostics), and what that turned on read back by the
#      shell: DIAG-ON.TXT in place of DIAG-OFF.TXT, and initcall_debug=1 log_buf_len=1M on the 8 entries of the two boot
#      menus.
#   D  two drives started from the firmware (OVMF, whose boot entry for a USB drive names no partition: the system cannot
#      learn from it which partition it started from), each time the first one in the boot order:
#        D1  two copies of the image as dd or Rufus write them: the start stops and says so (it turns the computer off
#            when Enter is pressed), and neither drive is changed;
#        D2  the drive of A and the drive of C, each written by the installer with identifiers of its own: the drive of A
#            starts, its first start makes its storage as large as the drive and restarts, and the drive of C is
#            untouched;
#        D3  the same with the drive of C first: it starts, and the drive of A is untouched.
#   E  LibreELEC Hades from the virtual disk again (automount off), with the drive of C and a USB drive of 1 GiB whose
#      logical sectors are of 4096 bytes (4Kn): the 4Kn drive is listed as not to be written, with why, and a write and
#      an update of it are refused (it is not touched). Then the drive of C is taken out while the installer waits for
#      the word that confirms an update of it, and a copy of it byte for byte put in its place (device_del and
#      device_add on the monitor: the same name, size, model, serial number and GUIDs, another sequence number of the
#      kernel): the update stops, and the copy is not touched; the same with a write, and a second copy. (One that had
#      been taken for the drive that was confirmed would have been written.)
#   T  LibreELEC Hades from the virtual disk (automount off), an empty USB drive, and another one that has a partition of
#      its own besides the two of a LibreELEC Hades. The commands of the tools of the installer, whole, as they are typed:
#      the image written to the drive; "check" finds it whole, alone and against the image; "this-pc"; a wait and an option
#      are chosen in its menus, its diagnostics are on and have saved something, and "diagnostics" copies it (what has not
#      been through the filter stays); 2 MiB of its SYSTEM are spoilt: "check" says so, "repair" writes the partition again,
#      and the storage has not changed by a byte, the wait, the option and the diagnostics are as they were, and "check" is
#      content. The same by the half that the window starts (tools_client.py), which does nothing on a drive that is not the
#      one that was shown. "remove --overwrite" takes the two partitions out of the second drive, and its other one has not
#      changed; the same by the half that the window starts, off a third drive that has a LibreELEC Hades alone, which is
#      overwritten whole; a mark that was in the storage of both, and in their system partitions, is nowhere on them. With another
#      word "remove" does nothing; and by itself it leaves the first drive without LibreELEC Hades.
#   M  LibreELEC Hades from the virtual disk (automount off) and two USB drives, the second one larger. The image is written
#      to the first one with a space for films (--films), a file is put in it, and the drive is left as after its first
#      start. In another start, "move" as it is typed: refused to the disk of the system and to the drive that it comes
#      from; cancelled by another name; and to the second drive, with the space for films of the first one mounted, which is
#      let go. The second drive has three partitions, "check" finds it whole, fsck.exfat and e2fsck find nothing in it, and the
#      file is the same; the first one, read on this side, has not changed by a byte. "remove" then takes LibreELEC Hades off
#      the second one, and its space for films stays, with the file.
# One VM at a time; refuses with less than 8 GB available. Writes only under $REGRESS_WORK/installer-qemu.
# Settings: REGRESS_OVMF_CODE and REGRESS_OVMF_VARS (default /usr/share/OVMF/OVMF_CODE_4M.fd and OVMF_VARS_4M.fd);
# REGRESS_VM_LIMIT, the seconds that the commands of a start may take (3600: those of T take three quarters of
# an hour in a PC that does other things too; the VM powers off when they end).
set -uo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/../lib/regress.sh"
rg_init installer-qemu
B=${1:?usage: installer_qemu.sh <build: the path of its .img.gz, .kernel and .tar without the extension> [d1|tools|move]}
ONLY=${2:-}
case $ONLY in '' | d1 | tools | move) ;; *) rg_fail "usage: installer_qemu.sh <build> [d1|tools|move]" ;; esac
INST=$HERE/../../hades-installer-linux/LibreELEC-Hades-Installer.py
CODE=${REGRESS_OVMF_CODE:-/usr/share/OVMF/OVMF_CODE_4M.fd}
VARS=${REGRESS_OVMF_VARS:-/usr/share/OVMF/OVMF_VARS_4M.fd}
R=$RG_W/run
LONG=${REGRESS_VM_LIMIT:-3600}
need=("$B.img.gz" "$CODE" "$VARS")
[ "$ONLY" = d1 ] || need+=("$B.kernel" "$B.tar" "$INST")
for f in "${need[@]}"; do [ -f "$f" ] || rg_fail "no $f"; done
[ -e /dev/kvm ] || rg_fail "no /dev/kvm"
avail=$(free -g | awk '/^Mem:/ { print $7 }')
[ "${avail:-0}" -ge 8 ] || rg_fail "only ${avail} GB available: wait"
IMG=$(basename "$B.img.gz") TAR=$(basename "$B.tar")
FAILS=0
pass() { echo "PASS: $1"; }
fail() { echo "FAIL: $1"; FAILS=$((FAILS + 1)); }
expect() { if [ "$1" = 0 ]; then pass "$2"; else fail "$2"; fi; }
# the output of the command of a transcript that starts with "$ <text>": up to its "== rc"
# (the text is given to awk through the environment: -v would turn the backslash and n in it into a new line)
out_of() { T="$2" awk 'index($0, "$ ") == 1 && index($0, ENVIRON["T"]) { on = 1; next } on && /^== rc/ { print; exit } on' "$1"; }
rc_of() { out_of "$1" "$2" | tail -n 1 | sed -n 's/^== rc //p'; }
has() { out_of "$1" "$2" | grep -q -F -- "$3"; }

rg_fresh "$R"
cd "$R" || exit 1
# (D1 alone needs none of the preparation)
if [ "$ONLY" != d1 ]; then
echo "== prep $(date -u +%T)"
# the disk of the system: the image, its storage grown to fill 4 GiB, a root shell on the second serial port
gzip -dc "$B.img.gz" > vm.img
ISIZE=$(stat -c %s vm.img)
truncate -s 4G vm.img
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
# The commands of a start (a.cmd, c.cmd), run in the system by autostart.sh (kodi-autostart.service, once it has
# started) one by one with run.sh: "$ <line>", what it prints and "== rc <status>", then "== done", on the second serial
# port (a file on this side), and then the VM powers off. Which ones: hadestest=<a|c> on the kernel command line.
# (A shell on a serial port that is a socket here held back what it printed until it was sent something more.)
I="python3 /storage/inst/inst.py"
cat > a.cmd << EOF
mkdir -p /storage/inst && mount -o ro /dev/vdb /storage/inst && ls /storage/inst
$I --lang en list
printf 'CONTINUE\nvda\n' | $I --lang en write /storage/inst/$IMG --to vda
printf 'CONTINUE\nvdb\n' | $I --lang en write /storage/inst/$IMG --to /dev/vdb
printf 'CONTINUE\nsdx\n' | $I --lang en write /storage/inst/$IMG --to sda
printf 'CONTINUE\nsda\n' | $I --lang en write /storage/inst/$IMG --to sda
echo 3 > /proc/sys/vm/drop_caches; python3 -I /storage/inst/ids_check.py /storage/inst/img.raw /dev/sda
sleep 3; grep -c ' sda[12]\$' /proc/partitions; grep -c '^/dev/sda' /proc/mounts
printf 'UPDATE\n' | $I --lang en update /storage/inst/$TAR --to sda
echo after-update; grep -c '^/dev/sda' /proc/mounts
EOF
cat > c.cmd << EOF
mkdir -p /storage/inst && mount -o ro /dev/vdb /storage/inst && sleep 5 && grep '^/dev/sda' /proc/mounts
printf 'UPDATE\n' | $I --lang en update /storage/inst/$TAR --to vda
printf 'UPDATE\n' | $I --lang en update /storage/inst/$TAR --to sda
P=\$(grep '^/dev/sda2 ' /proc/mounts | cut -d' ' -f2); [ -n "\$P" ] || { mkdir -p /tmp/s && mount -o ro /dev/sda2 /tmp/s && P=/tmp/s; }; ls -a "\$P/.update"; sha256sum "\$P/.update/$TAR"; python3 -I -c "import sys; sys.path.insert(0, '/usr/share/kodi/addons/service.libreelec.settings/resources/lib'); import hades_update as h; print('placed', h.placed(sys.argv[1]))" "\$P/.update"
printf 'CONTINUAR\nsda\n' | $I --lang es write /storage/inst/$IMG --to sda --diagnostics
sleep 5; P=\$(grep '^/dev/sda1 ' /proc/mounts | cut -d' ' -f2); [ -n "\$P" ] || { mkdir -p /tmp/f && mount -o ro /dev/sda1 /tmp/f && P=/tmp/f; }; echo diag-files; ls "\$P" | grep -i '^diag'; cat "\$P/syslinux.cfg" "\$P/EFI/BOOT/grub.cfg" | grep -o -E 'initcall_debug=[0-9]+|log_buf_len=[0-9]+M' | sort | uniq -c
EOF
# (E: ": <name>;" names a command for out_of. The drives are found by their sectors: K the one of 4096 bytes, C the
# drive of C. A command that is to meet a drive put in the place of C reads its sequence number first, and waits,
# before the word that it types, until C has another one: this side takes the drive out and puts the copy in once the
# installer has asked)
K="K=\$(grep -l '^4096\$' /sys/block/sd*/queue/logical_block_size | cut -d/ -f4)"
C="C=\$(grep -l '^512\$' /sys/block/sd*/queue/logical_block_size | cut -d/ -f4)"
SEQ="s=\$(cat /sys/block/\$C/diskseq); v=\$(cat /sys/block/\$C/dev)"
WAIT="w=0; while [ \$w -lt 300 ]; do n=\$(cat /sys/block/\$C/diskseq 2> /dev/null); [ -n \"\$n\" ] && [ \"\$n\" != \"\$s\" ] && break; sleep 1; w=\$((w + 1)); done; sleep 3; udevadm settle -t 30"
cat > e.cmd << EOF
mkdir -p /storage/inst && mount -o ro /dev/vdb /storage/inst && sleep 5 && for d in /sys/block/sd*; do echo "\${d##*/} \$(cat \$d/size) sectors of 512 bytes, logical sectors of \$(cat \$d/queue/logical_block_size), sequence number \$(cat \$d/diskseq)"; done
: 4kn-list; $K; echo "4kn \$K"; $I --lang en list | grep -A3 "^/dev/\$K"
: 4kn-write; $K; printf 'CONTINUE\n%s\n' "\$K" | $I --lang en write /storage/inst/$IMG --to "\$K"
: 4kn-update; $K; printf 'UPDATE\n' | $I --lang en update /storage/inst/$TAR --to "\$K"
: swap-update; $C; $SEQ; ( $WAIT; printf 'UPDATE\n' ) | $I --lang en update /storage/inst/$TAR --to "\$C"; r=\$?; echo "swapped: \$C \$s -> \$(cat /sys/block/\$C/diskseq) (device \$v -> \$(cat /sys/block/\$C/dev))"; exit \$r
: swap-write; $C; $SEQ; ( printf 'CONTINUE\n'; $WAIT; printf '%s\n' "\$C" ) | $I --lang en write /storage/inst/$IMG --to "\$C"; r=\$?; echo "swapped: \$C \$s -> \$(cat /sys/block/\$C/diskseq) (device \$v -> \$(cat /sys/block/\$C/dev))"; exit \$r
EOF
# (T: sda is the empty USB drive, sdb the one that has a partition of its own, sdc the one that has a LibreELEC Hades alone)
M="mkdir -p /tmp/f && mount /dev/sda1 /tmp/f && cd /tmp/f"
cat > t.cmd << EOF
mkdir -p /storage/inst && mount -o ro /dev/vdb /storage/inst && sleep 5 && cat /proc/partitions
: t-write; printf 'CONTINUE\nsda\n' | $I --lang en write /storage/inst/$IMG --to sda
: t-second; for n in 1 2; do for to in sdb\$((n + 1)) sdc\$n; do dd if=/dev/sda\$n of=/dev/\$to bs=1M conv=fsync 2> /dev/null || exit 1; done; done
: t-check-new; $I --lang en check --to sda
: t-check-image; $I --lang en check /storage/inst/$IMG --to sda
: t-this-pc; $I --lang en this-pc
: t-choose; $M && sed -i 's/^TIMEOUT .*/TIMEOUT 120/; s/start automatically in .*/start automatically in 12 seconds.../; s/ i915.hdmi_hdr_gmp=0/ i915.hdmi_hdr_gmp=1/' syslinux.cfg && sed -i 's/^set timeout=.*/set timeout="12"/; s/ i915.hdmi_hdr_gmp=0/ i915.hdmi_hdr_gmp=1/' EFI/BOOT/grub.cfg && mv DIAG-OFF.TXT DIAG-ON.TXT && mkdir -p hades-diag/2026-12-20-10.00.00 hades-diag/2026-12-19-10.00.00 && dd if=/dev/urandom of=hades-diag/2026-12-20-10.00.00/kernel.log bs=1000 count=300 2> /dev/null && echo 9 > hades-diag/2026-12-20-10.00.00/.filtered && echo raw > hades-diag/2026-12-19-10.00.00/kernel.log && sha256sum hades-diag/2026-12-20-10.00.00/kernel.log > /storage/diag.sum && grep -c 'hdmi_hdr_gmp=1' syslinux.cfg EFI/BOOT/grub.cfg; cd /; umount /tmp/f
: t-diagnostics; mkdir -p /storage/out && $I --lang en diagnostics --to sda --folder /storage/out && cd /storage/out/* && find . -type f && sha256sum -c SHA256SUMS.txt
: t-spoil; dd if=/dev/urandom of=/dev/sda1 bs=1M seek=300 count=2 conv=fsync 2>&1; sha256sum /dev/sda2 | cut -d' ' -f1 > /storage/before
: t-check-spoilt; $I --lang en check --to sda
: t-repair; printf 'CONTINUE\nUPDATE\n' | $I --lang en repair /storage/inst/$IMG --to sda
: t-storage; echo 3 > /proc/sys/vm/drop_caches; [ "\$(sha256sum /dev/sda2 | cut -d' ' -f1)" = "\$(cat /storage/before)" ] && echo storage the same
: t-check-repaired; $I --lang en check /storage/inst/$IMG --to sda
: t-kept; $M && grep -h '^TIMEOUT\|^set timeout\|start automatically' syslinux.cfg EFI/BOOT/grub.cfg; grep -c 'hdmi_hdr_gmp=1' syslinux.cfg EFI/BOOT/grub.cfg; ls | grep -i '^diag'; sha256sum -c /storage/diag.sum; cd /; umount /tmp/f
: t-half-other; python3 -I /storage/inst/tools_client.py /storage/inst/inst.py repair sda shown.serial=ANOTHER file=/storage/inst/$IMG answer=CONTINUE answer=UPDATE
: t-spoil-again; dd if=/dev/urandom of=/dev/sda1 bs=1M seek=300 count=2 conv=fsync 2>&1
: t-half-check; python3 -I /storage/inst/tools_client.py /storage/inst/inst.py check sda
: t-half-repair; python3 -I /storage/inst/tools_client.py /storage/inst/inst.py repair sda file=/storage/inst/$IMG answer=CONTINUE answer=UPDATE
: t-half-whole; python3 -I /storage/inst/tools_client.py /storage/inst/inst.py check sda file=/storage/inst/$IMG; [ "\$(sha256sum /dev/sda2 | cut -d' ' -f1)" = "\$(cat /storage/before)" ] && echo storage the same
: t-mark; for p in sdb2 sdb3 sdc1 sdc2; do mkdir -p /tmp/k && mount /dev/\$p /tmp/k && python3 -I /storage/inst/marks.py put /tmp/k; umount /tmp/k || exit 1; done; python3 -I /storage/inst/marks.py count sdb sdc
: t-shared; sha256sum /dev/sdb1 | cut -d' ' -f1 > /storage/shared; printf 'REMOVE\n' | $I --lang en remove --to sdb --overwrite; r=\$?; echo 3 > /proc/sys/vm/drop_caches; [ "\$(sha256sum /dev/sdb1 | cut -d' ' -f1)" = "\$(cat /storage/shared)" ] && echo its other partition the same; grep ' sdb' /proc/partitions; exit \$r
: t-alone; python3 -I /storage/inst/tools_client.py /storage/inst/inst.py remove sdc answer=+REMOVE
: t-marks; echo 3 > /proc/sys/vm/drop_caches; python3 -I /storage/inst/marks.py count sdb sdc; $I --lang en list | grep -A4 '^/dev/sdc'
: t-remove-no; printf 'YES\n' | $I --lang en remove --to sda; r=\$?; $I --lang en check --to sda; exit \$r
: t-remove; printf 'REMOVE\n' | $I --lang en remove --to sda
: t-after; sleep 2; $I --lang en check --to sda; grep ' sda' /proc/partitions; blkid /dev/sda1; which mkfs.exfat; $I --lang en list | grep -A4 '^/dev/sda'
EOF
# (M: sda is the first USB drive, sdb the second)
cat > m.cmd << EOF
mkdir -p /storage/inst && mount -o ro /dev/vdb /storage/inst && sleep 5 && cat /proc/partitions
: m-write; printf 'CONTINUE\nsda\n' | $I --lang en write /storage/inst/$IMG --films 10 --to sda
: m-film; mkdir -p /tmp/f && mount -t exfat /dev/sda3 /tmp/f && head -c 70000000 /dev/urandom > '/tmp/f/A film.mkv' && sha256sum '/tmp/f/A film.mkv' | cut -d' ' -f1 && umount /tmp/f
: m-fresh; printf 'sdb\n' | $I --lang en move --from sda --to sdb
: m-started; mkdir -p /tmp/s && mount /dev/sda2 /tmp/s && rm /tmp/s/.please_resize_me && mkdir /tmp/s/.kodi && echo mine > /tmp/s/.kodi/mine && umount /tmp/s
EOF
cat > n.cmd << EOF
mkdir -p /storage/inst && mount -o ro /dev/vdb /storage/inst && sleep 5 && cat /proc/partitions
: n-system; printf 'vda\n' | $I --lang en move --from sda --to vda
: n-itself; printf 'sda\n' | $I --lang en move --from sda --to sda
: n-no; printf 'sdx\n' | $I --lang en move --from sda --to sdb; r=\$?; grep ' sdb' /proc/partitions; exit \$r
: n-move; mkdir -p /tmp/f /var/media/Films && mount -t exfat -o ro /dev/sda3 /var/media/Films; printf 'sdb\n' | $I --lang en move --from sda --to sdb; r=\$?; grep -c '^/dev/sda' /proc/mounts; exit \$r
: n-after; echo 3 > /proc/sys/vm/drop_caches; grep ' sdb' /proc/partitions; fsck.exfat -n /dev/sdb3 && e2fsck -fn /dev/sdb2 && $I --lang en check --to sdb
: n-film; mkdir -p /tmp/s && mount -t exfat -o ro /dev/sdb3 /tmp/f && sha256sum '/tmp/f/A film.mkv' | cut -d' ' -f1 && umount /tmp/f && mount -o ro /dev/sdb2 /tmp/s && cat /tmp/s/.kodi/mine && umount /tmp/s
: n-remove; printf 'REMOVE\n' | $I --lang en remove --to sdb; r=\$?; grep ' sdb' /proc/partitions; mount -t exfat -o ro /dev/sdb3 /tmp/f && sha256sum '/tmp/f/A film.mkv' | cut -d' ' -f1 && umount /tmp/f; exit \$r
EOF
cat > run.sh << 'EOF'
while IFS= read -r line; do
  case $line in '' | '#'*) continue ;; esac
  echo "\$ $line"
  sh -c "$line" < /dev/null 2>&1
  echo "== rc $?"
done < "$1"
echo "== done"
EOF
cat > autostart.sh << 'EOF'
t=$(sed -n 's/.* hadestest=\([a-z]*\).*/\1/p' /proc/cmdline)
[ -n "$t" ] && ( sh /storage/.config/run.sh "/storage/.config/$t.cmd" > /dev/ttyS1 2>&1; poweroff ) &
EOF
debugfs -w -R "mkdir /.config" p2.img > /dev/null 2>&1 || true
for f in autostart.sh run.sh a.cmd c.cmd e.cmd t.cmd m.cmd n.cmd; do debugfs -w -R "write $f /.config/$f" p2.img > /dev/null; done
dd if=p2.img of=vm.img bs=1M oflag=seek_bytes seek=$((start * 512)) conv=notrunc status=none
rm -f p2.img
bootuuid=$(blkid -p -o value -s UUID --offset $(( $(field vm.img 1 start) * 512 )) vm.img 2> /dev/null)
diskuuid=$(blkid -p -o value -s UUID --offset $((start * 512)) vm.img 2> /dev/null)
# the second disk: the installer, the image and the update file (links: mke2fs copies them in)
mkdir data
cp "$INST" data/inst.py
cp "$HERE/ids_check.py" "$HERE/tools_client.py" "$HERE/marks.py" data/
gzip -dc "$B.img.gz" > img.raw
ln img.raw data/img.raw
ln "$B.img.gz" "data/$IMG" 2> /dev/null || cp "$B.img.gz" "data/$IMG"
ln "$B.tar" "data/$TAR" 2> /dev/null || cp "$B.tar" "data/$TAR"
mke2fs -q -t ext4 -L INST -d data data.img 4G
rg_rm "$R/data"
# the USB drive, empty
truncate -s 4G usb.img
cp "$VARS" vars.fd
echo "image $IMG ($ISIZE bytes unpacked), boot=$bootuuid disk=$diskuuid"
fi

# vm <name> kernel|firmware [<more kernel parameters>]: one start, its serial ports and monitor in the work folder; its
# USB drives the files of DRIVES (usb.img when it is not set), in that order, the first one first in the boot order,
# each <file>[:<more properties of its usb-storage>] (its device stick<n> from 0, for the monitor)
vm() {
  local name=$1 how=$2 more=${3:-} args i=0 f p line dev=()
  args=(-enable-kvm -machine q35 -m 3072 -smp 2 -cpu host -display none -nic none
        -serial "file:$R/$name-serial.log" -serial "file:$R/$name-sh.log"
        -monitor "unix:$R/$name-qm.sock,server,nowait" -device ich9-usb-ehci1,id=ehci)
  for f in ${DRIVES:-usb.img}; do
    p=; case $f in *:*) p=,${f#*:}; f=${f%%:*} ;; esac
    args+=(-drive "if=none,id=usb$i,file=$R/$f,format=raw")
    dev+=("usb-storage,bus=ehci.0,drive=usb$i,id=stick$i$p")
    i=$((i + 1))
  done
  if [ "$how" = kernel ]; then
    # (the line is put in the menus of this copy, or the seal would stop the start: lib/menu_line.py)
    line="boot=UUID=$bootuuid disk=UUID=$diskuuid grub_portable quiet console=ttyS0,115200 $more"
    python3 -I "$HERE/../lib/menu_line.py" "$R/vm.img" set "$line" > /dev/null || fail "$name: cannot put the kernel line in the menus"
    for f in "${dev[@]}"; do args+=(-device "$f"); done
    # (a display, as the other tests that start Kodi have: kodi.service, which starts autostart.sh and so the commands, waits
    # for the graphical target, which needs one)
    args+=(-vga none -device virtio-vga -drive "if=none,id=d0,file=$R/vm.img,format=raw" -device virtio-blk-pci,drive=d0
           -drive "if=none,id=d1,file=$R/data.img,format=raw,readonly=on" -device virtio-blk-pci,drive=d1
           -kernel "$B.kernel" -append "$line")
  else
    # (the drive first: -kernel takes boot index 0 for itself, so only this start names one)
    args+=(-device "${dev[0]},bootindex=0")
    for f in "${dev[@]:1}"; do args+=(-device "$f"); done
    args+=(-vga std -no-reboot -drive "if=pflash,format=raw,unit=0,readonly=on,file=$CODE"
           -drive "if=pflash,format=raw,unit=1,file=$R/vars.fd")
  fi
  setsid nohup timeout $((LONG + 300)) systemd-run --user --scope -q -p MemoryMax=4G -p MemorySwapMax=0 \
    qemu-system-x86_64 "${args[@]}" > "$R/$name-qemu.log" 2>&1 < /dev/null &
  # (a start that QEMU refuses is said at once, with QEMU's words, instead of after the wait for its shell)
  sleep 3
  pgrep -f "$R/$name-qm.sock" > /dev/null || fail "$name: QEMU did not start: $(tr '\n' ' ' < "$R/$name-qemu.log")"
}
# wait_vm <name> <s>: until the VM has powered off by itself (its commands have ended), at most <s> seconds; then
# what they printed, without the carriage returns of the terminal, in <name>.log
wait_vm() {
  local t0
  t0=$(date +%s)
  while pgrep -f "$R/$1-qm.sock" > /dev/null && [ $(( $(date +%s) - t0 )) -lt "$2" ]; do sleep 5; done
  if pgrep -f "$R/$1-qm.sock" > /dev/null; then quit_vm "$1"; echo "== stuck: still running after $2 s" >> "$R/$1-sh.log"; fi
  tr -d '\r' < "$R/$1-sh.log" > "$R/$1.log"
}
quit_vm() {
  python3 -I - "$R/$1-qm.sock" << 'PY'
import socket, sys, time
try:
    s = socket.socket(socket.AF_UNIX); s.connect(sys.argv[1]); s.settimeout(3); time.sleep(0.3)
    try: s.recv(65536)
    except Exception: pass
    s.sendall(b'quit\n'); time.sleep(1)
except Exception as e:
    print('monitor:', e)
PY
  local i
  for i in $(seq 1 30); do pgrep -f "$R/$1-qm.sock" > /dev/null || return 0; sleep 1; done
  pkill -f "$R/$1-qm.sock"
}
# mon <name> <command>: a command to the monitor of a VM
mon() {
  python3 -I - "$R/$1-qm.sock" "$2" << 'PY'
import socket, sys, time
try:
    s = socket.socket(socket.AF_UNIX); s.connect(sys.argv[1]); s.settimeout(3); time.sleep(0.3)
    try: s.recv(65536)
    except Exception: pass
    s.sendall(sys.argv[2].encode() + b'\n'); time.sleep(1)
except Exception as e:
    print('monitor:', e)
PY
}
# wait_end <name> <s>: until the VM has ended by itself, at most <s> seconds; 0 when it did, with the seconds in TOOK
wait_end() {
  local t0
  t0=$(date +%s)
  while pgrep -f "$R/$1-qm.sock" > /dev/null && [ $(( $(date +%s) - t0 )) -lt "$2" ]; do sleep 5; done
  TOOK=$(( $(date +%s) - t0 ))
  ! pgrep -f "$R/$1-qm.sock" > /dev/null
}
# resized <drive> <size of its partition 2 before, in sectors> <log>: its storage partition and file system fill the drive
resized() {
  python3 -I - "$1" "$(field "$1" 2 start)" "$(field "$1" 2 size)" "$2" << 'PY' > "$3"
import os, struct, sys
path, start, size, before = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4])
with open(path, 'rb') as f:
    f.seek(start * 512 + 1024)
    sb = f.read(1024)
magic, = struct.unpack_from('<H', sb, 0x38)
blocks = struct.unpack_from('<I', sb, 4)[0] | (struct.unpack_from('<I', sb, 0x150)[0] << 32)
bsize = 1024 << struct.unpack_from('<I', sb, 24)[0]
mounts, = struct.unpack_from('<H', sb, 0x34)
drive = os.path.getsize(path)
print(f'partition 2: {before * 512} -> {size * 512} bytes, ending {drive - (start + size) * 512} bytes before the end of '
      f'the drive; ext4 {hex(magic)}: {blocks * bsize} bytes, mounted {mounts} times')
# (it ends where the drive does, but for the backup of the GPT and an alignment: under 2 MiB)
ok = (magic == 0xEF53 and size > before and drive - (start + size) * 512 < 2 ** 21 and blocks * bsize > 0.98 * size * 512
      and mounts > 0)
print('RESIZED' if ok else 'NOT RESIZED')
PY
  grep -q '^RESIZED' "$3"
}

# case_d1: D1 (img.raw and vars.fd in the work folder)
case_d1() {
  cp --sparse=always img.raw c1.img
  cp --sparse=always img.raw c2.img
  raw=$(sha256sum < img.raw)
  DRIVES="c1.img c2.img" vm d1 firmware
  sleep 150
  if pgrep -f "$R/d1-qm.sock" > /dev/null; then
    mon d1 "screendump $R/d1.ppm"
    mon d1 "sendkey ret"
    wait_end d1 90; ended=$?
    pgrep -f "$R/d1-qm.sock" > /dev/null && quit_vm d1
    [ $ended = 0 ]; expect $? "D1: two copies of the image: the start stops (after 150 s it waits, and Enter turns the computer off: hades_stop; its screen in d1.ppm)"
  else
    fail "D1: two copies of the image: the start went on, or ended, by itself within 150 s"
  fi
  [ "$(sha256sum < c1.img)" = "$raw" ] && [ "$(sha256sum < c2.img)" = "$raw" ]; expect $? "D1: neither copy was changed"
  rm -f c1.img c2.img
}
if [ "$ONLY" = d1 ]; then
  echo "== D1 $(date -u +%T)"
  gzip -dc "$B.img.gz" > img.raw
  cp "$VARS" vars.fd
  case_d1
  rm -f img.raw
  echo "== end $(date -u +%T): $FAILS failed"
  [ $FAILS = 0 ] && echo "ALL PASSED" || echo "FAILED: $FAILS"
  exit 0
fi

# case_tools: T
case_tools() {
  local L=t.log at=2048
  # the second drive: a partition with files of its own, and after it room for the two of LibreELEC Hades (t-second fills them:
  # with those of the image as they are, the system of the image would not start next to them, D1)
  mkdir own && seq 1 200000 > own/film.txt && mke2fs -q -t ext4 -L FILMS -d own own.img 300M && rg_rm "$R/own"
  truncate -s 1536M shared.img
  { echo 'label: gpt'; echo "start=$at, size=614400, type=0FC63DAF-8483-4772-8E79-3D69D8477DE4"
    sfdisk -d img.raw | sed -n 's/.*size= *\([0-9]*\), type=\([0-9A-F-]*\).*/\1 \2/p' | awk '{ print "size=" $1 ", type=" $2 }'; } | sfdisk -q shared.img
  dd if=own.img of=shared.img bs=1M oflag=seek_bytes seek=$((at * 512)) conv=notrunc status=none
  rm -f own.img
  # the third one: only room for the two of LibreELEC Hades
  truncate -s 1536M alone.img
  { echo 'label: gpt'; echo 'first-lba: 2048'; sfdisk -d img.raw | sed -n 's/.*size= *\([0-9]*\), type=\([0-9A-F-]*\).*/size=\1, type=\2/p'; } | sfdisk -q alone.img
  DRIVES="usb.img:serial=HADESUSB0001 shared.img:serial=HADESUSB0002 alone.img:serial=HADESUSB0003" vm t kernel "hadestest=t systemd.mask=udevil-mount@.service"
  wait_vm t "$LONG"
  # ok <name of the command> <its exit status> <text that it has to say>... <- what is expected>
  ok() {
    local n=$1 rc=$2 x good=0
    shift 2
    [ "$(rc_of $L ": $n;")" = "$rc" ] || good=1
    while [ $# -gt 1 ]; do x=$1; shift; has $L ": $n;" "$x" || good=1; done
    expect $good "T: $1"
  }
  grep -q '^== done' $L; expect $? "T: every command ran ($(tail -n 1 $L))"
  [ "$(grep -c 'Traceback' $L)" = 0 ]; expect $? "T: no command broke"
  ok t-write 0 'written and read back, identical' "the image is written to the empty drive"
  ok t-second 0 "its two partitions are copied to the second drive and to the third"
  ok t-check-new 0 'Everything is in its place' 'its own checksums say that it is as it was written' "check: the new drive is whole"
  ok t-check-image 0 'Everything is in its place' 'Read whole, and the same as that of' "check: ... and the same as the image"
  ok t-this-pc 0 'This system is running in a virtual machine' "this-pc says where it runs"
  ok t-choose 0 "a wait, an option and the diagnostics are chosen on the drive"
  ok t-diagnostics 0 './2026-12-20-10.00.00/kernel.log: OK' '1 folder stays on the drive' "diagnostics: what the filter has seen is copied and checked, and the rest stays"
  ok t-check-spoilt 1 'Not as it was written: SYSTEM' 'It can be repaired' "check: a SYSTEM that was spoilt is told"
  ok t-repair 0 'LibreELEC Hades is updated' "repair: the system partition is written again"
  ok t-storage 0 'storage the same' "repair: the storage has not changed by a byte"
  ok t-check-repaired 0 'Everything is in its place' 'Read whole, and the same as that of' "check: the repaired drive is whole"
  ok t-kept 0 'TIMEOUT 120' 'set timeout="12"' 'start automatically in 12 seconds...' 'DIAG-ON.TXT' 'kernel.log: OK' "repair: the wait, the diagnostics and what they saved are as they were"
  [ "$(out_of $L ': t-kept;' | grep 'cfg:')" = "$(out_of $L ': t-choose;' | grep 'cfg:')" ] && has $L ': t-kept;' 'syslinux.cfg:'; expect $? "T: repair: the option is on in the same entries ($(out_of $L ': t-kept;' | grep 'cfg:' | tr '\n' ' '))"
  ok t-half-other 1 'The disk has changed since you chose it' "the half of the window: nothing is done on a drive that is not the one shown"
  ok t-half-check 1 "'rows':" "'broken': True" 'steps of its progress' "the half of the window: check tells the spoilt SYSTEM in its rows"
  ok t-half-repair 0 "'gone': ['Partition 1:" 'LibreELEC Hades is updated' "the half of the window: repair"
  ok t-half-whole 0 "'broken': False" 'storage the same' "the half of the window: check finds it whole, and the storage is the same"
  ok t-mark 0 'sdb 6 marks' 'sdc 6 marks' "a mark is on the two drives whose LibreELEC Hades is overwritten"
  ok t-alone 0 'LibreELEC Hades is removed' 'Everything it held was overwritten (1.6 GB)' 'steps of its progress' "'can_stop': True" "the half of the window: remove, overwriting a drive that has LibreELEC Hades alone, which is a normal one again"
  ok t-marks 0 'sdb 0 marks' 'sdc 0 marks' 'It can be written' "remove --overwrite: the mark is nowhere on either"
  ok t-shared 0 'LibreELEC Hades is removed' 'Everything it held was overwritten' 'What else is on that disk stays as it is' 'its other partition the same' "remove --overwrite: the two partitions go, and the other one of the disk has not changed"
  [ "$(out_of $L ': t-shared;' | grep -c ' sdb[0-9]')" = 1 ]; expect $? "T: remove: the system sees one partition on that disk ($(out_of $L ': t-shared;' | grep -o ' sdb[0-9]*' | tr -d '\n'))"
  sfdisk --verify shared.img > t-shared.log 2>&1; expect $? "T: remove: the two copies of its table are whole ($(tail -n 1 t-shared.log))"
  ok t-remove-no 1 'Cancelled. Nothing was changed.' 'Everything is in its place' "remove: with another word nothing changes"
  ok t-remove 0 'LibreELEC Hades is removed' "remove: the drive that is only of LibreELEC Hades"
  ok t-after 0 'It has no LibreELEC Hades' 'It can be written' "... has none any more, and can be written"
  rm -f shared.img alone.img
}
if [ "$ONLY" = tools ]; then
  echo "== T $(date -u +%T)"
  case_tools
  echo "== end $(date -u +%T): $FAILS failed"
  rm -f vm.img usb.img img.raw data.img
  [ $FAILS = 0 ] && echo "ALL PASSED" || echo "FAILED: $FAILS"
  exit 0
fi

# case_move: M
case_move() {
  local L=m.log film before
  rm -f first.img second.img
  truncate -s 12G first.img
  truncate -s 13G second.img
  # ok <name of the command> <its exit status> <text that it has to say>... <what is expected>
  ok() {
    local n=$1 rc=$2 x good=0
    shift 2
    [ "$(rc_of $L ": $n;")" = "$rc" ] || good=1
    while [ $# -gt 1 ]; do x=$1; shift; has $L ": $n;" "$x" || good=1; done
    expect $good "M: $1"
  }
  DRIVES="first.img:serial=HADESUSB0001 second.img:serial=HADESUSB0002" vm m kernel "hadestest=m systemd.mask=udevil-mount@.service"
  wait_vm m "$LONG"
  grep -q '^== done' $L; expect $? "M: every command of the first start ran ($(tail -n 1 $L))"
  ok m-write 0 'written and read back, identical' "the image is written to the first drive, with a space for films"
  ok m-film 0 "a film is put in its space for films"
  film=$(out_of $L ': m-film;' | grep -E '^[0-9a-f]{64}$')
  ok m-fresh 1 'has not started yet' "a drive that never started is not moved, and it says what to do"
  ok m-started 0 "the first drive is left as after its first start"
  before=$(sha256sum < first.img)
  L=n.log
  DRIVES="first.img:serial=HADESUSB0001 second.img:serial=HADESUSB0002" vm n kernel "hadestest=n systemd.mask=udevil-mount@.service"
  wait_vm n "$LONG"
  grep -q '^== done' $L; expect $? "M: every command of the second start ran ($(tail -n 1 $L))"
  [ "$(cat m.log n.log | grep -c 'Traceback')" = 0 ]; expect $? "M: no command broke"
  ok n-system 1 'cannot be written' "a move to the disk of the system is refused"
  ok n-itself 1 'It is the drive that you move from' "... and one to the drive that it moves from"
  ok n-no 1 'Cancelled. Nothing was written.' "another name than that of the drive: nothing is done"
  [ "$(out_of $L ': n-no;' | grep -c ' sdb')" = 1 ]; expect $? "M: ... and the second drive has nothing on it"
  ok n-move 0 'written and read back, identical' 'Hades is on the other disk, with everything' "LibreELEC Hades moves to the second drive"
  [ "$(out_of $L ': n-move;' | grep -xE '[0-9]+')" = 0 ]; expect $? "M: the space for films that was mounted is let go, and nothing of the first drive is mounted after it"
  ok n-after 0 'Everything is in its place' "the second drive: fsck.exfat, e2fsck and check find it whole"
  [ "$(out_of $L ': n-after;' | grep -c ' sdb[123]$')" = 3 ]; expect $? "M: ... with its three partitions"
  [ -n "$film" ] && has $L ': n-film;' "$film" && has $L ': n-film;' mine; expect $? "M: ... the film and a file of the storage are the same"
  [ "$(sha256sum < first.img)" = "$before" ]; expect $? "M: the first drive has not changed by a byte"
  sfdisk --verify second.img > m-second.log 2>&1; expect $? "M: the two copies of the table of the second drive are whole ($(tail -n 1 m-second.log))"
  ok n-remove 0 'Your space for films stays, with what it holds.' 'LibreELEC Hades is removed' "$film" "remove: LibreELEC Hades goes, and the space for films stays, with the film"
  [ "$(out_of $L ': n-remove;' | grep ' sdb' | awk '{ print $4 }' | tr '\n' ' ')" = 'sdb sdb3 ' ]; expect $? "M: ... the only partition of that drive"
  rm -f first.img second.img
}
if [ "$ONLY" = move ]; then
  echo "== M $(date -u +%T)"
  case_move
  echo "== end $(date -u +%T): $FAILS failed"
  rm -f vm.img usb.img img.raw data.img
  [ $FAILS = 0 ] && echo "ALL PASSED" || echo "FAILED: $FAILS"
  exit 0
fi

# ---- A
echo "== A $(date -u +%T)"
vm a kernel "hadestest=a systemd.mask=udevil-mount@.service"
wait_vm a "$LONG"
L=a.log
grep -q '^== done' $L; expect $? "A: every command ran ($(tail -n 1 $L))"
out_of $L ' list' | grep -A3 '^/dev/sda' | grep -q 'can be written'; expect $? "A: the list offers the USB drive"
out_of $L ' list' | grep -A3 '^/dev/vda' | grep -q 'Not written: This Linux system starts from it'; expect $? "A: the list does not offer the disk of the system, and says why"
[ "$(rc_of $L 'to vda')" = 1 ] && has $L 'to vda' 'cannot be written. This Linux system starts from it'; expect $? "A: a write to the disk of the system is refused"
[ "$(rc_of $L 'to /dev/vdb')" = 1 ] && has $L 'to /dev/vdb' 'cannot be written'; expect $? "A: a write to the disk of the image is refused"
[ "$(rc_of $L "sdx")" = 1 ] && has $L "sdx" 'Cancelled. Nothing was written.'; expect $? "A: a write with the wrong name typed is cancelled"
has $L "CONTINUE\nsda" 'Nothing signed by LibreELEC Hades vouches for this file'; expect $? "A: the image of a build of one's own is said to be unsigned, and asked about"
[ "$(rc_of $L "CONTINUE\nsda")" = 0 ] && has $L "CONTINUE\nsda" 'written and read back, identical'; expect $? "A: the image is written to the USB drive and read back by the installer"
out_of $L 'ids_check' > a-ids.log
grep -q '^ALL PASSED' a-ids.log; expect $? "A: what the drive holds, read in the system with the caches dropped, has identifiers of its own and nothing else differs from the image (ids_check.py: $(grep -c '^PASS' a-ids.log) passed, $(grep -c '^FAIL' a-ids.log) failed; $(grep '^sda: disk' a-ids.log))"
out_of $L 'proc/partitions' | head -n 2 | tr '\n' ' ' | grep -q '^2 0 '; expect $? "A: the system sees the two partitions of the drive, and nothing mounts them"
[ "$(rc_of $L 'update')" = 1 ] && has $L 'update' 'free, and the update needs'; expect $? "A: an update of a drive that has never started is refused for its room, with why"
has $L 'update' 'LibreELEC Hades on it: ' && ! has $L 'update' 'its version cannot be read'; expect $? "A: the installer reads the version on the drive ($(out_of $L update | grep -o 'LibreELEC Hades on it: .*'))"
[ "$(out_of $L after-update | tail -n 2 | head -n 1)" = 0 ]; expect $? "A: the installer leaves nothing of the drive mounted"
s2=$(field usb.img 2 start) n2=$(field usb.img 2 size)
dd if=usb.img of=a-storage.img bs=512 skip="$s2" count="$n2" status=none
/usr/sbin/e2fsck -fn a-storage.img > a-e2fsck.log 2>&1; expect $? "A: e2fsck finds the storage of the drive clean ($(tail -n 1 a-e2fsck.log))"
rm -f a-storage.img
cp --sparse=always usb.img usb-a.img

# ---- B
echo "== B $(date -u +%T)"
p2before=$(field usb.img 2 size)
vm b firmware
t0=$(date +%s)
while pgrep -f "$R/b-qm.sock" > /dev/null && [ $(( $(date +%s) - t0 )) -lt 400 ]; do sleep 5; done
took=$(( $(date +%s) - t0 ))
pgrep -f "$R/b-qm.sock" > /dev/null && { quit_vm b; fail "B: the drive did not restart within 400 s"; } || pass "B: the USB drive started from the firmware and restarted after ${took} s (its first start)"
resized usb.img "$p2before" b-check.log; expect $? "B: the storage partition and its file system fill the drive: $(head -n 1 b-check.log)"

# ---- C
echo "== C $(date -u +%T)"
vm c kernel hadestest=c
wait_vm c "$LONG"
L=c.log
grep -q '^== done' $L; expect $? "C: every command ran ($(tail -n 1 $L))"
out_of $L 'grep' | grep -q '/var/media/'; expect $? "C: LibreELEC mounted the drive as any drive plugged in ($(out_of $L grep | grep -o '/var/media/[A-Z]*' | tr '\n' ' '))"
[ "$(rc_of $L 'to vda')" = 1 ] && has $L 'to vda' 'cannot be updated. This Linux system uses it'; expect $? "C: an update of the disk of the system is refused"
[ "$(rc_of $L "$TAR --to sda")" = 0 ] && has $L "$TAR --to sda" 'is in the folder of updates of the drive, written and read back'; expect $? "C: the update file is copied to the drive and read back"
has $L "$TAR --to sda" 'LibreELEC Hades asks on its screen before it installs it'; expect $? "C: an update file that nothing signed names is said to need a yes on the screen"
sum=$(cut -d' ' -f1 "$B.tar.sha256")
out_of $L 'sha256sum' | grep -q "^$sum "; expect $? "C: the file in the folder of updates is the update file ($sum)"
out_of $L 'sha256sum' | grep -q "^placed \[.*/.update/$TAR'\]"; expect $? "C: the client of the system takes it as the update of its next start (hades_update.placed)"
[ "$(rc_of $L 'lang es write')" = 0 ] && has $L 'lang es write' 'Desmontado /var/media/' && has $L 'lang es write' 'idénticos'; expect $? "C: the image is written again over the mounted drive (unmounted first), in Spanish"
has $L 'lang es write' 'Con el diagnóstico encendido: el archivo DIAG-ON.TXT y la línea del kernel del diagnóstico en sus 8 entradas' && has $L 'lang es write' 'El diagnóstico está encendido'; expect $? "C: --diagnostics: the installer says what it turns on (the switch and the kernel line on the 8 entries), and that it is on"
out_of $L 'diag-files' | grep -q -i -x 'diag-on.txt' && ! out_of $L 'diag-files' | grep -q -i 'diag-off'; expect $? "C: --diagnostics: the drive has DIAG-ON.TXT and no DIAG-OFF.TXT ($(out_of $L diag-files | grep -i '^diag' | tr '\n' ' '))"
d=$(out_of $L 'diag-files' | grep -E '[0-9]+ (initcall_debug|log_buf_len)=' | tr -s ' ' | sed 's/^ //' | sort | tr '\n' ' ')
[ "$d" = "8 initcall_debug=1 8 log_buf_len=1M " ]; expect $? "C: --diagnostics: the two boot menus say initcall_debug=1 log_buf_len=1M on their 8 entries, and nothing else ($d)"

# ---- D
echo "== D $(date -u +%T)"
python3 -I "$HERE/ids_check.py" --ids img.raw usb-a.img usb.img > d-ids.log 2>&1
grep -q '^ALL PASSED' d-ids.log; expect $? "D: the drives of A and of C have identifiers of their own, not the image's nor each other's"
case_d1
pa=$(field usb-a.img 2 size) pc=$(field usb.img 2 size) sc=$(sha256sum < usb.img)
DRIVES="usb-a.img usb.img" vm d2 firmware
wait_end d2 400 || { quit_vm d2; fail "D2: the drive of A did not restart within 400 s"; }
resized usb-a.img "$pa" d2-check.log; expect $? "D2: the drive of A started first (its first start, ${TOOK} s): its storage fills the drive: $(head -n 1 d2-check.log)"
[ "$(sha256sum < usb.img)" = "$sc" ]; expect $? "D2: the drive of C was not touched"
sa=$(sha256sum < usb-a.img)
DRIVES="usb.img usb-a.img" vm d3 firmware
wait_end d3 400 || { quit_vm d3; fail "D3: the drive of C did not restart within 400 s"; }
resized usb.img "$pc" d3-check.log; expect $? "D3: the drive of C started first (its first start, ${TOOK} s): its storage fills the drive: $(head -n 1 d3-check.log)"
[ "$(sha256sum < usb-a.img)" = "$sa" ]; expect $? "D3: the drive of A was not touched"

# ---- E
echo "== E $(date -u +%T)"
cp --sparse=always usb.img e-copy1.img
cp --sparse=always usb.img e-copy2.img
truncate -s 1G e-4kn.img
sc=$(sha256sum < usb.img) s4=$(sha256sum < e-4kn.img)
# swap <text of the question> <device out> <file in> <name of the device in>: once the installer has asked the
# question, the drive out of the VM and the file in, with the same serial number (QEMU makes one from the port, and
# the port of a drive put in is another); 1 when the question did not come
swap() {
  local t0
  t0=$(date +%s)
  until tr -d '\r' < "$R/e-sh.log" | grep -q -F -- "$1"; do
    pgrep -f "$R/e-qm.sock" > /dev/null && [ $(( $(date +%s) - t0 )) -lt 600 ] || return 1
    sleep 1
  done
  mon e "device_del $2"
  sleep 5
  mon e "drive_add 0 if=none,id=$4,file=$R/$3,format=raw"
  mon e "device_add usb-storage,bus=ehci.0,drive=$4,id=$4,serial=HADESUSB0001"
}
DRIVES="usb.img:serial=HADESUSB0001 e-4kn.img:logical_block_size=4096,physical_block_size=4096" vm e kernel "hadestest=e systemd.mask=udevil-mount@.service"
swap 'to copy the update to the drive:' stick0 e-copy1.img copy1; q1=$?
swap 'to erase it and write the image:' copy1 e-copy2.img copy2; q2=$?
wait_vm e "$LONG"
L=e.log
grep -q '^== done' $L; expect $? "E: every command ran ($(tail -n 1 $L))"
k=$(out_of $L '4kn-list' | sed -n 's/^4kn //p')
[ -n "$k" ] && out_of $L '4kn-list' | grep -q 'Its sectors are 4096 bytes long'; expect $? "E: the list does not offer the drive whose sectors are of 4096 bytes ($k), and says why ($(grep -E '^sd[a-z]+ ' $L | tr '\n' ' '))"
[ "$(rc_of $L '4kn-write')" = 1 ] && has $L '4kn-write' "cannot be written. Its sectors are 4096 bytes long"; expect $? "E: a write to the drive of sectors of 4096 bytes is refused, with why"
[ "$(rc_of $L '4kn-update')" = 1 ] && has $L '4kn-update' "cannot be updated. Its sectors are 4096 bytes long"; expect $? "E: an update of it is refused, with why"
[ "$(sha256sum < e-4kn.img)" = "$s4" ]; expect $? "E: the drive of sectors of 4096 bytes was not touched"
# (the same name, sda or another, with another sequence number: "swapped: <name> <before> -> <after> (device ...)")
swapped() { out_of $L "$1" | awk '$1 == "swapped:" && $3 != "" && $5 != "" && $3 != $5 { print; ok = 1 } END { exit !ok }'; }
[ $q1 = 0 ] && [ "$(rc_of $L 'swap-update')" = 1 ] && has $L 'swap-update' 'The drive changed while it was being prepared. Nothing was written: start again.' && swapped swap-update > /dev/null
expect $? "E: an update whose drive was taken out at its question and a copy of it, byte for byte, put in its place under the same name stops, and says so ($(out_of $L swap-update | grep '^swapped:'))"
[ "$(sha256sum < e-copy1.img)" = "$sc" ]; expect $? "E: the copy was not touched"
[ $q2 = 0 ] && [ "$(rc_of $L 'swap-write')" = 1 ] && has $L 'swap-write' 'The drive changed while it was being prepared. Nothing was written: start again.' && swapped swap-write > /dev/null
expect $? "E: the same with a write: it stops before anything is written, and says so ($(out_of $L swap-write | grep '^swapped:'))"
[ "$(sha256sum < e-copy2.img)" = "$sc" ]; expect $? "E: the second copy was not touched"
rm -f e-copy1.img e-copy2.img e-4kn.img

# ---- T
echo "== T $(date -u +%T)"
rm -f usb.img
truncate -s 4G usb.img
case_tools

# ---- M
echo "== M $(date -u +%T)"
case_move
echo "== end $(date -u +%T): $FAILS failed"
rm -f vm.img usb.img usb-a.img img.raw data.img
[ $FAILS = 0 ] && echo "ALL PASSED" || echo "FAILED: $FAILS"
