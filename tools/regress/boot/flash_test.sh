#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Host test of how the init of the initramfs (packages/sysutils/busybox/scripts/init) finds and mounts the boot partition
# and the storage (hades_find_disks, mount_flash): the wait, the USB controllers taken out of DMA translation when the
# partition is not there (after the wait, or after a shorter one when the kernel log has a fault of the IOMMU for one of
# them), what is left translated and why, and what the screen says when it is not found at all, or found and not mounted
# (hades_flash_report). And which partition is /flash and which /storage when more than one carries their identifier
# (boot=UUID=, disk=UUID=): looked for once every USB mass storage interface with a driver has its disk, with the
# partitions that the kernel read in it, and nothing of that changed since the look before, /flash the one that the PC
# started from (/sys/kernel/security/hades/bootpart), /storage the one on its disk; otherwise the start stops. A disk of
# a case is a file of its /dev once the kernel could open it (an open fails before; in the kernel it then waits for the
# read of the partition table): a second disk with a copy that is there, its partition table still being read, or one
# that can be opened a moment before that read begins, stops the start too (case 20b); a disk without a medium is not
# waited for (case 21b). The start takes the USB disks at the look after the one that finds them all there (a tenth
# of a second later): the times of the cases with a USB disk count that look. The functions are taken from the init (from its comment "# Hades: the boot partition (mount_flash)" to the end
# of mount_flash, and sys_path) and run by the busybox of an initramfs on a /sys and a /proc of files like those of a
# laptop with an Intel Core Ultra (issue 35): the xHCI of the chipset (00:14.0) in a group with its shared memory and its
# Wi-Fi, the xHCI of the Type-C ports (00:0d.0) in a group of its own, the graphics outside the IOMMU. blkid, mount,
# dmesg, usleep, hades_stop and hades_seal_say are stand-ins: blkid shows the file systems of the case when the case
# says so (at once, from the second look, never, or once the group of 00:14.0 is in passthrough), mount mounts unless
# the case says not, and each usleep moves /proc/uptime on by its microseconds (the init looks every tenth of a second).
#
# The USB disks are waited for only where a USB disk could be taken for the boot partition: not for the partition that
# the firmware names on a disk of the PC (an NVMe, or a SATA disk neither on USB nor removable), nor for a storage on its
# disk (cases 22 to 27); and a USB disk that has its disk a moment after the stick costs that moment, not a second
# (case 21).
#
# The report names each USB device, the first three errors of USB and USB4 (its driver, the role switch of USB, the
# host interfaces), at most eight devices (case 16), and the tables of ACPI that did not load, with a word on the BIOS
# when the DSDT is one of them, or the errors of their code that the kernel went past to load them (case 17).
#
# The secret of the drive (linux-9930 to 9932; hades_drive_*, cases 28 to 37): the storage that proves the drive, and the
# boot partition on its disk, are taken whatever else carries their identifiers and their PARTUUIDs (a copy that root
# wrote), at once where no other partition of the PC proves a drive; with two that prove it (a copy made with dd) or
# none, as before. A drive that proves nothing starts, with Secure Boot, only after the yes of a person at the computer
# (hades-ask, whose devices are the matter of system_start_test.py: here it answers what the case says), and the screen
# says what it is; a list without entries is no exception (case 33); a start that cannot be proven (a boot partition over the network, a storage on
# another disk) is asked every time, and a medium put in the place of the drive during the start is asked about again
# (case 37). The kernel is a stand-in (hades_drive_order: the list, and the devices whose partition proves it).
#
# Once the partition is mounted, a start with DMA translation sets kernel.iommu_group_type_locked (hades_iommu_lock), and
# says so in the kernel log when the kernel has no such switch; that is done before /flash/post-flash.sh runs (read in the
# text of mount_flash: the hook is at a fixed path of the boot partition; which hooks run at all is the matter of
# system_start_test.py).
#
# Usage: flash_test.sh <busybox> <init>
# Then each of its mutations (a copy of the init with one rule taken out) must fail at least one check: "mutation Mn
# caught". Exit 0 when every check passes and every mutation is caught, 1 otherwise, 2 when the test could not run.
set -u
export LC_ALL=C
BBI=${1:-}; INIT=${2:-}
[ -x "$BBI" ] && [ -f "$INIT" ] || { echo "usage: $0 <busybox> <init>"; exit 2; }
T=$(mktemp -d) || exit 2
trap 'rm -rf -- "$T"' EXIT
# REGRESS_BOOT_JOBS defaults to one. The partition runner sets it explicitly.
BOOT_HERE=$(dirname -- "$0") || exit 2
source "$BOOT_HERE/mutation_pool.sh" || exit 2
boot_setup 57 55 "$BOOT_HERE/flash.expected" || { echo "Cannot prepare boot tests" >&2; exit 2; }

# the functions of the init under test ($1) into $2
extract() {
  awk '/^sys_path\(\) \{$/ {on = 1} on {print} on && /^\}$/ {exit}' "$1" > "$2"
  awk '/^# Hades: the boot partition \(mount_flash\)/ {on = 1} on {print} on && /^mount_flash\(\) \{$/ {last = 1} last && /^\}$/ {exit}' "$1" |
    sed 's#>/dev/console$#>\&2#' >> "$2"
  grep -q '^hades_find_disks() {$' "$2" && grep -q '^hades_mount_found() {$' "$2" && grep -q '^mount_flash() {$' "$2" &&
    [ "$(tail -n 1 "$2")" = "}" ] && ! grep -E '(^|[^A-Za-z_])/sys/' "$2" | grep -v '^ *#' | grep -q .
}

R=$T/root
pcidev() { # address class vendor device [driver] [group]
  local d=$R/sys/devices/pci0000:00/$1
  mkdir -p "$d"
  echo "$2" > "$d/class"; echo "$3" > "$d/vendor"; echo "$4" > "$d/device"
  ln -s "../../../devices/pci0000:00/$1" "$R/sys/bus/pci/devices/$1"
  if [ -n "${5:-}" ]; then
    mkdir -p "$R/sys/bus/pci/drivers/$5"; : >> "$R/sys/bus/pci/drivers/$5/bind"; : >> "$R/sys/bus/pci/drivers/$5/unbind"
    ln -s "../../../bus/pci/drivers/$5" "$d/driver"
  fi
  if [ -n "${6:-}" ]; then
    mkdir -p "$R/sys/kernel/iommu_groups/$6/devices"
    ln -s "../../../kernel/iommu_groups/$6" "$d/iommu_group"
    ln -s "../../../../devices/pci0000:00/$1" "$R/sys/kernel/iommu_groups/$6/devices/$1"
  fi
}
group() { echo "$2" > "$R/sys/kernel/iommu_groups/$1/type"; }
# the computer of issue 35, as far as this needs it; $1: the kind of domain of the groups (DMA-FQ for Run, identity for
# the entry "Run (internal disks read-only)")
laptop() {
  local template=$T/laptop-$1
  rm -rf -- "$R" || exit 2
  if [[ -d $template ]]; then
    cp -a "$template" "$R" || exit 2
    return 0
  fi
  mkdir -p "$R/sys/bus/pci/devices" "$R/sys/block" "$R/sys/bus/usb/devices" "$R/proc/sys/kernel" "$R/dev"
  pcidev 0000:00:14.0 0x0c0330 0x8086 0x7e7d xhci_pch 7
  pcidev 0000:00:14.2 0x050000 0x8086 0x7e7f "" 7
  pcidev 0000:00:14.3 0x028000 0x8086 0x7e40 "" 7
  pcidev 0000:00:0d.0 0x0c0330 0x8086 0x7ec0 xhci_tcss 5
  pcidev 0000:00:02.0 0x030000 0x8086 0x7d51 i915
  group 7 "$1"; group 5 "$1"
  echo "10.00 20.00" > "$R/proc/uptime"
  echo 0 > "$R/now-us"
  echo "7.4.0-rc4" > "$R/proc/sys/kernel/osrelease"
  if [ "$1" = identity ]; then
    echo "boot=UUID=2611-1611 disk=UUID=x grub_portable quiet" > "$R/proc/cmdline"
  else
    echo "boot=UUID=2611-1611 disk=UUID=x grub_portable quiet initcall_blacklist=nvme_init,ahci_pci_driver_init lockdown=integrity iommu.passthrough=0 intel_iommu=on,igfx_off" > "$R/proc/cmdline"
  fi
  : > "$R/kmsg"; : > "$R/dmesg"
  # (what blkid shows when the case says that the drive is there)
  printf '%s\n' '/dev/sda1: LABEL="LIBREELEC" UUID="2611-1611" TYPE="vfat"' '/dev/sda2: LABEL="STORAGE" UUID="x" TYPE="ext4"' > "$R/blkid"
  cp -a "$R" "$template" || exit 2
}
# a USB stick that the kernel sees (sda, its partitions, its USB device)
stick() {
  mkdir -p "$R/sys/devices/pci0000:00/0000:00:14.0/usb3/3-1/3-1:1.0/host0/target0:0:0/0:0:0:0/block/sda"
  ln -s "../devices/pci0000:00/0000:00:14.0/usb3/3-1/3-1:1.0/host0/target0:0:0/0:0:0:0/block/sda" "$R/sys/block/sda"
  echo 60751872 > "$R/sys/block/sda/size"
  : > "$R/dev/sda"
  local u=$R/sys/devices/pci0000:00/0000:00:14.0/usb3/3-1
  echo 0951 > "$u/idVendor"; echo 1666 > "$u/idProduct"; echo DataTraveler 3.0 > "$u/product"; echo 5000 > "$u/speed"
  echo 60A44C413B1AF2B0 > "$u/serial"
  mkdir -p "$R/sys/block/sda/device"; echo "Kingston" > "$R/sys/block/sda/device/vendor"
  echo "DataTraveler 3.0" > "$R/sys/block/sda/device/model"
  echo 08 > "$u/3-1:1.0/bInterfaceClass"
  ln -s "../../../devices/pci0000:00/0000:00:14.0/usb3/3-1" "$R/sys/bus/usb/devices/3-1"
  ln -s "../../../devices/pci0000:00/0000:00:14.0/usb3" "$R/sys/bus/usb/devices/usb3"
  ln -s "../../../devices/pci0000:00/0000:00:14.0/usb3/3-1/3-1:1.0" "$R/sys/bus/usb/devices/3-1:1.0"
  mkdir -p "$R/sys/bus/usb/drivers/usb-storage"
  ln -s "../../../../../../bus/usb/drivers/usb-storage" "$u/3-1:1.0/driver"
  partition sda 1 1a2b3c4d-0001-4000-8000-00000000aa01
  partition sda 2 1a2b3c4d-0002-4000-8000-00000000aa02
  printf '%s\n' '/dev/sda1: LABEL="LIBREELEC" UUID="2611-1611" TYPE="vfat"' '/dev/sda2: LABEL="STORAGE" UUID="x" TYPE="ext4"' > "$R/blkid"
}
# partition <disk> <n> <PARTUUID>: a partition of a disk that /sys/block has
partition() {
  local n
  mkdir -p "$R/sys/block/$1/$1$2" "$R/sys/class/block/$1$2"
  echo "$2" > "$R/sys/block/$1/$1$2/partition"
  echo "$2" > "$R/sys/class/block/$1$2/partition"
  printf 'MAJOR=8\nPARTN=%s\nPARTUUID=%s\n' "$2" "$3" > "$R/sys/class/block/$1$2/uevent"
  # (the sequence number of its disk: a new one for each disk, as the kernel gives them)
  if [ ! -e "$R/sys/block/$1/diskseq" ]; then
    n=$(cat "$R/seqn" 2>/dev/null || echo 0); n=$((n + 1)); echo $n > "$R/seqn"
    echo "$n" > "$R/sys/block/$1/diskseq"
  fi
  if [ ! -e "$R/sys/class/block/$1$2/dev" ]; then
    n=$(cat "$R/devn" 2>/dev/null || echo 0); n=$((n + 1)); echo $n > "$R/devn"
    echo "8:$n" > "$R/sys/class/block/$1$2/dev"
  fi
}
# the secret of the drive: a list of $1 entries (none: no list the kernel can read), the partitions $2... proving it
drive() {
  local p
  echo "$1" > "$R/drive-entries"
  shift
  for p; do cat "$R/sys/class/block/$p/dev" >> "$R/drive-proven"; done
}
# the firmware started the kernel with Secure Boot (the file of the seal says it)
sb() { mkdir -p "$R/sys/kernel/security/hades"; printf 'unsealed\nsecureboot=yes\n' > "$R/sys/kernel/security/hades/seal"; }
# a person at the computer who answers the question of hades-ask with a yes
yes_() { echo 0 > "$R/ask"; }
# a second USB disk (sdb, on 3-2) with a copy of the stick: its partitions carry the same identifiers, their PARTUUIDs
# their own; $1: "late" when its disk is not there yet (the interface has its driver); "unread" when its disk is there
# and the kernel reads its partition table until $2 microseconds of sleep (it cannot be opened until then, and has no
# partitions); "unscanned" when the disk can be opened at once, its partitions there only at $2
second() {
  local u=$R/sys/devices/pci0000:00/0000:00:14.0/usb3/3-2
  mkdir -p "$u/3-2:1.0"
  echo 0781 > "$u/idVendor"; echo 5581 > "$u/idProduct"; echo 5000 > "$u/speed"; echo 08 > "$u/3-2:1.0/bInterfaceClass"
  ln -s "../../../devices/pci0000:00/0000:00:14.0/usb3/3-2" "$R/sys/bus/usb/devices/3-2"
  ln -s "../../../devices/pci0000:00/0000:00:14.0/usb3/3-2/3-2:1.0" "$R/sys/bus/usb/devices/3-2:1.0"
  ln -s "../../../../../../bus/usb/drivers/usb-storage" "$u/3-2:1.0/driver"
  cat > "$R/second-disk" << EOF
mkdir -p "$u/3-2:1.0/host1/target1:0:0/1:0:0:0/block/sdb"
ln -s "../devices/pci0000:00/0000:00:14.0/usb3/3-2/3-2:1.0/host1/target1:0:0/1:0:0:0/block/sdb" "$R/sys/block/sdb"
echo 60751872 > "$R/sys/block/sdb/size"
EOF
  cat > "$R/second-read" << EOF
: > "$R/dev/sdb"
printf '%s\n' '/dev/sdb1: LABEL="LIBREELEC" UUID="2611-1611" TYPE="vfat"' '/dev/sdb2: LABEL="STORAGE" UUID="x" TYPE="ext4"' >> "$R/blkid"
EOF
  case "${1:-}" in
    late) cat "$R/second-disk" "$R/second-read" > "$R/on-sleep" ;;
    unread | unscanned)
      . "$R/second-disk"
      [ $1 = unscanned ] && : > "$R/dev/sdb"
      # (the partitions come with the read: written here as partition writes them)
      { cat "$R/second-read"
        for n in 1 2; do
          echo "mkdir -p \"$R/sys/block/sdb/sdb$n\" \"$R/sys/class/block/sdb$n\""
          echo "echo $n > \"$R/sys/block/sdb/sdb$n/partition\"; echo $n > \"$R/sys/class/block/sdb$n/partition\""
          echo "printf 'MAJOR=8\\nPARTN=$n\\nPARTUUID=1a2b3c4d-000$n-4000-8000-00000000bb0$n\\n' > \"$R/sys/class/block/sdb$n/uevent\""
          echo "echo 8:9$n > \"$R/sys/class/block/sdb$n/dev\""
        done; } > "$R/at-hook"
      echo "$2" > "$R/at-us"
      return ;;
    *) . "$R/second-disk"; . "$R/second-read" ;;
  esac
  partition sdb 1 1a2b3c4d-0001-4000-8000-00000000bb01
  partition sdb 2 1a2b3c4d-0002-4000-8000-00000000bb02
}
# a USB disk of films (sdd, on 3-3; its own files): $1 "now", "never" (the interface has its driver, its disk does not
# come), "at" with $2 microseconds of sleep after which its disk comes, or "empty": a card reader without a card (its
# disk there, without a medium: its size 0, and it cannot be opened)
films() {
  local u=$R/sys/devices/pci0000:00/0000:00:14.0/usb3/3-3
  mkdir -p "$u/3-3:1.0"
  echo 1058 > "$u/idVendor"; echo 25a2 > "$u/idProduct"; echo 5000 > "$u/speed"; echo 08 > "$u/3-3:1.0/bInterfaceClass"
  ln -s "../../../devices/pci0000:00/0000:00:14.0/usb3/3-3" "$R/sys/bus/usb/devices/3-3"
  ln -s "../../../devices/pci0000:00/0000:00:14.0/usb3/3-3/3-3:1.0" "$R/sys/bus/usb/devices/3-3:1.0"
  mkdir -p "$R/sys/bus/usb/drivers/usb-storage"
  ln -s "../../../../../../bus/usb/drivers/usb-storage" "$u/3-3:1.0/driver"
  cat > "$R/films-disk" << EOF
mkdir -p "$u/3-3:1.0/host3/target3:0:0/3:0:0:0/block/sdd"
ln -s "../devices/pci0000:00/0000:00:14.0/usb3/3-3/3-3:1.0/host3/target3:0:0/3:0:0:0/block/sdd" "$R/sys/block/sdd"
EOF
  case "$1" in
    empty) . "$R/films-disk"; echo 0 > "$R/sys/block/sdd/size"; return ;;
  esac
  cat >> "$R/films-disk" << EOF
: > "$R/dev/sdd"
echo '/dev/sdd1: LABEL="Films" UUID="5A1E7C2B1E7C0A41" TYPE="ntfs"' >> "$R/blkid"
EOF
  case "$1" in
    now) . "$R/films-disk" ;;
    at) cp "$R/films-disk" "$R/at-hook"; echo "$2" > "$R/at-us" ;;
  esac
}
# an NVMe disk of the PC (nvme0n1) with a copy of the stick: its partitions carry the identifiers of /flash and /storage,
# their PARTUUIDs their own (the installer for Windows writes them into partitions it makes)
nvme() {
  local d=$R/sys/devices/pci0000:00/0000:00:1d.0/0000:3a:00.0/nvme/nvme0/nvme0n1
  mkdir -p "$d"
  ln -s "../devices/pci0000:00/0000:00:1d.0/0000:3a:00.0/nvme/nvme0/nvme0n1" "$R/sys/block/nvme0n1"
  echo 0 > "$d/removable"
  partition nvme0n1 p1 1a2b3c4d-0001-4000-8000-0000000000c1
  partition nvme0n1 p2 1a2b3c4d-0002-4000-8000-0000000000c2
  printf '%s\n' '/dev/nvme0n1p1: LABEL="LIBREELEC" UUID="2611-1611" TYPE="vfat"' '/dev/nvme0n1p2: LABEL="STORAGE" UUID="x" TYPE="ext4"' > "$R/blkid"
}
# a SATA disk of the PC (sdc, on the AHCI controller) with the same copy; $1: what its removable says
sata() {
  local d=$R/sys/devices/pci0000:00/0000:00:17.0/ata1/host2/target2:0:0/2:0:0:0/block/sdc
  mkdir -p "$d"
  ln -s "../devices/pci0000:00/0000:00:17.0/ata1/host2/target2:0:0/2:0:0:0/block/sdc" "$R/sys/block/sdc"
  echo "$1" > "$d/removable"
  partition sdc 1 1a2b3c4d-0001-4000-8000-0000000000d1
  partition sdc 2 1a2b3c4d-0002-4000-8000-0000000000d2
  printf '%s\n' '/dev/sdc1: LABEL="LIBREELEC" UUID="2611-1611" TYPE="vfat"' '/dev/sdc2: LABEL="STORAGE" UUID="x" TYPE="ext4"' > "$R/blkid"
}
# the partition that the firmware says the PC started from (its BootCurrent entry), as linux-9829 tells it
bootpart() { mkdir -p "$R/sys/kernel/security/hades"; echo "$1" > "$R/sys/kernel/security/hades/bootpart"; }

# the script that a case runs: the functions, the stand-ins, and $1 (what it calls)
harness() {
  cat > "$T/run.sh" <<EOF
. "$T/fn.sh"
HADES_BOOT_SYS=$R/sys
HADES_BOOT_PROC=$R/proc
HADES_BOOT_DEV=$R/dev
HADES_BOOT_KMSG=$R/kmsg
HADES_FLASH_WAIT=3
HADES_FLASH_FAULT_WAIT=2
MACHINE_UID=
HADES_SETTLE_WAIT=2
MACHINE_UID=
RUN_FSCK_DISKS=
progress() { :; }
wakeonlan() { :; }
hades_line_check() { :; }
error() { echo "*** Error in mount_flash: \$1: \$2 ***" >&2; return 1; }
hades_stop() { echo "stopped: \$1"; exit 9; }
hades_seal_say() { echo "\$1" >> "$R/said"; }
mount_part() { echo "mount_part \$*" >> "$R/calls"; }
dmesg() { cat "$R/dmesg"; }
blkid() {
  case "\$(cat "$R/when" 2>/dev/null)" in
    now) cat "$R/blkid" ;;
    second)
      echo t >> "$R/tries"
      [ \$(grep -c . "$R/tries") -ge 2 ] && cat "$R/blkid" ;;
    passthrough)
      if [ "\$(cat "$R/sys/kernel/iommu_groups/7/type")" = identity ]; then
        echo a >> "$R/after"
        [ \$(grep -c . "$R/after") -ge 3 ] && cat "$R/blkid"
      fi ;;
  esac
  return 0
}
usleep() {
  local t
  read t < "$R/now-us"
  t=\$((t + \$1))
  echo "\$t" > "$R/now-us"
  printf '%d.%02d 0\n' \$((10 + t / 1000000)) \$(((t / 10000) % 100)) > "$R/proc/uptime"
  echo "\$1" >> "$R/sleeps"
  if [ -f "$R/on-sleep" ]; then . "$R/on-sleep"; rm -f "$R/on-sleep"; fi
  if [ -f "$R/at-hook" ] && [ \$t -ge \$(cat "$R/at-us") ]; then . "$R/at-hook"; rm -f "$R/at-hook"; fi
}
HADES_DRIVE_ASK=3
hades_script_runs() { return 1; }
hades_drive_order() {
  echo "\$1" >> "$R/drive-orders"
  case "\$1" in
    entries)
      [ -f "$R/drive-entries" ] || return 1
      # (a list that cannot be read the first n times it is asked for, then the one of drive-entries)
      if [ -s "$R/drive-unreadable" ] && [ "\$(cat "$R/drive-unreadable")" -gt 0 ]; then
        echo \$((\$(cat "$R/drive-unreadable") - 1)) > "$R/drive-unreadable"; echo "entries unreadable"
      else
        echo "entries \$(cat "$R/drive-entries")"
      fi ;;
    "check "*)
      if [ "\$(cat "$R/drive-entries")" = unreadable ]; then echo "unusable list"
      elif grep -q -x -F -- "\${1#check }" "$R/drive-proven" 2>/dev/null; then echo proven; else echo none; fi ;;
    *) echo "unusable order" ;;
  esac
}
mount() {
  echo "mount \$*" >> "$R/calls"
  if [ -e "$R/nomount" ]; then
    echo "mount: mounting \$3 on \$4 failed: Invalid argument" >&2
    return 1
  fi
  return 0
}
$1
echo "returned \$?"
echo "boot=\$boot disk=\$disk fsck=\$(echo \$RUN_FSCK_DISKS)"
echo "how=\$HADES_DRIVE_HOW"
EOF
}
run() { # what to call
  local status=0
  harness "$1" || exit 2
  : > "$R/calls" || exit 2
  printf '#!%s\necho "asked $*" >&2\nexit $(cat "%s" 2>/dev/null || echo 1)\n' "$T/bb/sh" "$R/ask" > "$T/bin/hades-ask"
  chmod 755 "$T/bin/hades-ask" || exit 2
  rm -f "$R/sleeps" "$R/after" "$R/tries" "$R/said" "$R/drive-orders"
  echo 0 > "$R/now-us" 2>/dev/null
  env -i PATH="$T/bin:$T/bb" "$T/bb/sh" "$T/run.sh" > "$T/out" 2>&1 || status=$?
  if (( status != 0 )); then
    # The fake hades_stop is the only early exit in the harness.
    (( status == 9 )) && grep -q '^stopped: ' "$T/out" || {
      echo "Boot command failed ($status)" >&2
      cat "$T/out" >&2
      exit 2
    }
  fi
}

FAILS=0
NOTRUN=0
check() {
  boot_record "$1"
  if [ "$2" = 0 ]; then echo "  ok   $1"; else echo "  FAIL $1"; FAILS=$((FAILS + 1)); [ -n "${FLASH_DEBUG:-}" ] && sed 's/^/     | /' "$T/out"; fi
}
has() { grep -q -F -- "$1" "$T/out"; }
report_before_error() {
  awk '
    /Try: restart/ { reports++; report = NR }
    /Error in mount_flash/ { errors++; error_line = NR }
    END { exit !(reports == 1 && errors == 1 && report < error_line) }
  ' "$1"
}
no_flash_mount() {
  local status=0
  grep -F /flash "$R/calls" > /dev/null || status=$?
  (( status == 1 ))
}
kmsg() { grep -q -F -- "$1" "$R/kmsg" && ! grep -q -v '^hades-boot: ' "$R/kmsg"; }
# the time slept, in seconds ("0.3", "2")
sleeps() { [ -f "$R/sleeps" ] && awk '{ s += $1 } END { printf "%g\n", s / 1000000 }' "$R/sleeps" || echo 0; }
unbound() { cat "$R/sys/bus/pci/drivers/$1/unbind"; }
bound() { cat "$R/sys/bus/pci/drivers/$1/bind"; }

cases() {
  mkdir -p "$T/bin"
  extract "$1" "$T/fn.sh" || { echo "  FAIL the functions are not in the init"; FAILS=$((FAILS + 1)); return; }

  echo "1. Run, the stick there at once: found at the first look and taken at the next, its two partitions, mounted by"
  echo "   its device, nothing else done or said"
  laptop DMA-FQ; stick; echo now > "$R/when"
  run 'boot=UUID=2611-1611; disk=UUID=x; RUN_FSCK_DISKS=" $boot $disk"; hades_find_disks && mount_flash'
  has "returned 0" && [ "$(sleeps)" = 0.1 ] && [ ! -s "$R/kmsg" ] && [ "$(cat "$R/sys/kernel/iommu_groups/7/type")" = DMA-FQ ] &&
    [ -z "$(unbound xhci_pch)$(unbound xhci_tcss)" ] && grep -q -x "mount -o ro,noatime /dev/sda1 /flash" "$R/calls" &&
    has "boot=/dev/sda1 disk=/dev/sda2 fsck=/dev/sda1 /dev/sda2" &&
    grep -q -x "the boot partition: /dev/sda1 (UUID=2611-1611, PARTUUID 1a2b3c4d-0001-4000-8000-00000000aa01)" "$R/said"
  check "1 at once" $?

  echo "2. Run, never there, no fault: after the wait both groups of USB go to passthrough (one each), then the report"
  laptop DMA-FQ
  printf '%s\n' "<6>[    0.201310] iommu: Default domain type: Translated (set via kernel command line)" \
    "<3>[    3.100000] usb 3-1: device descriptor read/64, error -110" \
    "<3>[   25.422810] sd 0:0:0:0: [sda] Synchronize Cache(10) failed: Result: hostbyte=0x01 driverbyte=DRIVER_OK" > "$R/dmesg"
  run 'boot=UUID=2611-1611; disk=; hades_find_disks'
  has "returned 1" && [ "$(sleeps)" = 4 ] &&
    [ "$(cat "$R/sys/kernel/iommu_groups/7/type")" = identity ] && [ "$(cat "$R/sys/kernel/iommu_groups/5/type")" = identity ] &&
    [ "$(unbound xhci_pch)" = 0000:00:14.0 ] && [ "$(unbound xhci_tcss)" = 0000:00:0d.0 ] &&
    [ "$(bound xhci_pch)" = 0000:00:14.0 ] && [ "$(bound xhci_tcss)" = 0000:00:0d.0 ] &&
    kmsg "LibreELEC Hades: no boot drive with DMA translation on the USB controllers (none after 3 s)"
  check "2a passthrough after the wait, drivers let go and taken again" $?
  has "00:14.0 [8086:7e7d], 00:14.2 [8086:7e7f], 00:14.3 [8086:7e40] (group 7)" && has "00:0d.0 [8086:7ec0] (group 5)"
  check "2b the devices of each group are named" $?
  has "LibreELEC Hades did not find its boot partition UUID=2611-1611 (waited 4 s; 14 s since the kernel started)." &&
    ! has "mount said" &&
    has "Entry: internal disks hidden, kernel locked down, DMA translation; kernel 7.4.0-rc4" &&
    has "Disks: none. File systems: none" &&
    has "USB controllers: 00:0d.0 [8086:7ec0] xhci_tcss identity, 00:14.0 [8086:7e7d] xhci_pch identity. USB devices: 0; storage: none" &&
    has "Kernel log: 0 fault(s) of the IOMMU, 1 error(s) of USB" &&
    has "First error: usb 3-1: device descriptor read/64, error -110" && ! has "First fault" &&
    has "The USB controllers were taken out of DMA translation, and the drive is still not there." &&
    has 'Try: restart, choose "Start and see the disks of the PC" in the boot menu, or another USB port. A photo of this screen is a report.' &&
    has "*** Error in mount_flash: mount_common: Could not mount UUID=2611-1611 ***"
  check "2c the report on the screen, before the error" $?
  report_before_error "$T/out" &&
    kmsg "Try: restart"
  check "2d the report comes before the shell, and is in the kernel log too" $?

  echo "3. Run, the stick only seen in passthrough: found, the wait begun again, and said"
  laptop DMA-FQ; echo passthrough > "$R/when"
  run 'boot=UUID=2611-1611; disk=; hades_find_disks'
  has "returned 0" && kmsg "the boot partition was found with the USB controllers in passthrough" && ! has "did not find"
  check "3 found after the step" $?

  echo "4. Run, a fault of the IOMMU for 00:14.0 in the kernel log: the step after the shorter wait (2 s), not the whole one"
  laptop DMA-FQ; echo passthrough > "$R/when"
  echo "<3>[    2.500000] DMAR: [DMA Read NO_PASID] Request device [00:14.0] fault addr 0x7a3f1000 [fault reason 0x06] PTE Read access is not set" > "$R/dmesg"
  run 'boot=UUID=2611-1611; disk=; hades_find_disks'
  # (1 s before the step, then two looks a tenth of a second apart until the third try in passthrough)
  has "returned 0" && [ "$(sleeps)" = 1.2 ] && kmsg "(an IOMMU fault for one of them in the kernel log, none after 2 s)"
  r=$?; check "4 fault of the IOMMU ($(sleeps) s)" $r

  echo "4b. Run, the same fault, the stick there at the second look: nothing changed, nothing said"
  laptop DMA-FQ; stick; echo second > "$R/when"
  echo "<3>[    2.500000] DMAR: [DMA Read NO_PASID] Request device [00:14.0] fault addr 0x7a3f1000 [fault reason 0x06] PTE Read access is not set" > "$R/dmesg"
  run 'boot=UUID=2611-1611; disk=; hades_find_disks'
  has "returned 0" && [ "$(sleeps)" = 0.2 ] && [ ! -s "$R/kmsg" ] && [ "$(cat "$R/sys/kernel/iommu_groups/7/type")" = DMA-FQ ] &&
    [ -z "$(unbound xhci_pch)$(unbound xhci_tcss)" ]
  check "4b a fault, the drive slow: translation kept" $?

  echo "5. Run, a fault of the IOMMU for another device (00:1f.3): the step only after the wait"
  laptop DMA-FQ; echo passthrough > "$R/when"
  echo "<3>[    2.500000] DMAR: [DMA Write NO_PASID] Request device [00:1f.3] fault addr 0x1000 [fault reason 0x05] PTE Write access is not set" > "$R/dmesg"
  run 'boot=UUID=2611-1611; disk=; hades_find_disks'
  # (the step once the third second is looked at, then two looks a tenth of a second apart)
  has "returned 0" && [ "$(sleeps)" = 2.2 ] && kmsg "(none after 3 s)"
  r=$?; check "5 a fault of another device ($(sleeps) s)" $r

  echo "6. The entry Run (internal disks read-only), never there: nothing changed, the report says the entry"
  laptop identity
  run 'boot=UUID=2611-1611; disk=; hades_find_disks'
  has "returned 1" && [ "$(sleeps)" = 2 ] && [ -z "$(unbound xhci_pch)$(unbound xhci_tcss)" ] &&
    [ "$(cat "$R/sys/kernel/iommu_groups/7/type")" = identity ] && has "Entry: as LibreELEC starts; kernel" &&
    ! has "The USB controllers" && ! kmsg "LibreELEC Hades: no boot drive with"
  check "6 internal entry" $?

  echo "7. A controller of Renesas (it takes its firmware from a file) in its group: left translated, and said"
  laptop DMA-FQ
  pcidev 0000:05:00.0 0x0c0330 0x1912 0x0014 xhci_renesas 9; group 9 DMA-FQ
  run 'boot=UUID=2611-1611; disk=; hades_find_disks'
  [ "$(cat "$R/sys/kernel/iommu_groups/9/type")" = DMA-FQ ] && [ -z "$(unbound xhci_renesas)" ] &&
    has "05:00.0 [1912:0014]: 05:00.0 [1912:0014] is a controller of Renesas, which takes its firmware from a file" &&
    [ "$(cat "$R/sys/kernel/iommu_groups/7/type")" = identity ]
  check "7 Renesas kept" $?

  echo "8. A group with graphics that a driver has: left translated, and said"
  laptop DMA-FQ
  pcidev 0000:c4:00.0 0x030000 0x1002 0x164e amdgpu 11
  pcidev 0000:c4:00.3 0x0c0330 0x1022 0x15b6 xhci_amd 11; group 11 DMA-FQ
  run 'boot=UUID=2611-1611; disk=; hades_find_disks'
  [ "$(cat "$R/sys/kernel/iommu_groups/11/type")" = DMA-FQ ] && [ -z "$(unbound amdgpu)" ] &&
    [ -z "$(unbound xhci_amd)" ] && has "its group has the graphics c4:00.0 [1002:164e], which would lose the screen"
  check "8 graphics kept" $?

  echo "9. A bridge in the group of a controller: its port driver is not let go of"
  laptop DMA-FQ
  pcidev 0000:00:1c.0 0x060400 0x8086 0x7e38 pcieport 13
  pcidev 0000:02:00.0 0x0c0330 0x1b21 0x2142 xhci_asm 13; group 13 DMA-FQ
  run 'boot=UUID=2611-1611; disk=; hades_find_disks'
  [ "$(cat "$R/sys/kernel/iommu_groups/13/type")" = identity ] && [ -z "$(unbound pcieport)" ] &&
    [ "$(unbound xhci_asm)" = 0000:02:00.0 ] && [ "$(bound xhci_asm)" = 0000:02:00.0 ]
  check "9 bridge kept bound" $?

  echo "10. The kernel refuses passthrough to a group: left translated, said, and the driver takes it again"
  if [ "$(id -u)" = 0 ]; then
    echo "  not run: a file that cannot be written stands for the refusal, and root writes it"; NOTRUN=$((NOTRUN + 1))
  else
  laptop DMA-FQ
  chmod 444 "$R/sys/kernel/iommu_groups/5/type"
  run 'boot=UUID=2611-1611; disk=; hades_find_disks'
  [ "$(cat "$R/sys/kernel/iommu_groups/5/type")" = DMA-FQ ] && [ "$(unbound xhci_tcss)" = 0000:00:0d.0 ] &&
    [ "$(bound xhci_tcss)" = 0000:00:0d.0 ] &&
    has "00:0d.0 [8086:7ec0]: the kernel kept its group translated"
  check "10 refused" $?
  fi

  echo "11. The stick found and not mounted: the report, its disk, file systems, USB device, the fault of the IOMMU, and"
  echo "    what mount said, then the error"
  laptop DMA-FQ; stick; echo now > "$R/when"; : > "$R/nomount"
  echo "<3>[    2.500000] DMAR: [DMA Read NO_PASID] Request device [00:14.0] fault addr 0x7a3f1000 [fault reason 0x06] PTE Read access is not set" > "$R/dmesg"
  run 'boot=UUID=2611-1611; disk=; hades_find_disks && mount_flash'
  has "Disks: sda USB 31.1 GB. File systems: sda1 vfat LIBREELEC 2611-1611; sda2 ext4 STORAGE x" &&
    has "USB devices: 1; storage: 3-1 [0951:1666] DataTraveler 3.0 5000 Mb/s" &&
    has "Kernel log: 1 fault(s) of the IOMMU, 0 error(s) of USB" &&
    has "First fault: DMAR: [DMA Read NO_PASID] Request device [00:14.0] fault addr 0x7a3f1000" &&
    has "mount said: mount: mounting /dev/sda1 on /flash failed: Invalid argument" &&
    has "*** Error in mount_flash: mount_common: Could not mount /dev/sda1 (UUID=2611-1611) ***" && [ "$(sleeps)" = 2.1 ]
  check "11 report of what is seen" $?

  echo "12. UUID= and LABEL= are looked for by their file system, in either letter case, and mounted by their device; a"
  echo "    network boot partition, and a device, as before"
  laptop DMA-FQ; stick; echo now > "$R/when"
  run 'boot=UUID=2611-1611; disk=; hades_find_disks && mount_flash'
  grep -q -x "mount -o ro,noatime /dev/sda1 /flash" "$R/calls" && ! grep -q mount_part "$R/calls"
  r1=$?
  run 'boot=LABEL=LibreElec; disk=LABEL=STORAGE; hades_find_disks && mount_flash'
  grep -q -x "mount -o ro,noatime /dev/sda1 /flash" "$R/calls" && has "boot=/dev/sda1 disk=/dev/sda2 "
  r2=$?
  run 'boot=NFS=10.0.0.1:/srv; disk=NFS=10.0.0.1:/st; hades_find_disks && mount_flash'
  grep -q -x "mount_part NFS=10.0.0.1:/srv /flash ro,noatime" "$R/calls" && has "boot=NFS=10.0.0.1:/srv disk=NFS=10.0.0.1:/st "
  r3=$?
  run 'boot=/dev/sda1; disk=; hades_find_disks && mount_flash'
  grep -q -x "mount_part /dev/sda1 /flash ro,noatime" "$R/calls"
  r4=$?
  [ $r1 = 0 ] && [ $r2 = 0 ] && [ $r3 = 0 ] && [ $r4 = 0 ]
  check "12 the kinds of boot= ($r1 $r2 $r3 $r4)" $?

  echo "13. Once it is mounted, a start with DMA translation keeps the groups of the IOMMU as they are; others do not"
  L=$R/proc/sys/kernel/iommu_group_type_locked
  laptop DMA-FQ; stick; echo now > "$R/when"
  run 'boot=UUID=2611-1611; disk=; hades_find_disks && mount_flash'
  [ "$(cat "$L" 2>/dev/null)" = 1 ] && [ ! -s "$R/kmsg" ]
  r1=$?
  laptop identity; stick; echo now > "$R/when"
  run 'boot=UUID=2611-1611; disk=; hades_find_disks && mount_flash'
  [ ! -e "$L" ]
  r2=$?
  laptop DMA-FQ; stick; echo now > "$R/when"; mkdir "$L"
  run 'boot=UUID=2611-1611; disk=; hades_find_disks && mount_flash'
  grep -q -x "hades-iommu: this kernel cannot keep the domains of the IOMMU as they are (kernel.iommu_group_type_locked): a program that runs as root can take a device out of DMA translation" "$R/kmsg"
  r3=$?
  [ $r1 = 0 ] && [ $r2 = 0 ] && [ $r3 = 0 ]
  check "13 the switch of the IOMMU ($r1 $r2 $r3)" $?

  echo "14. The groups of the IOMMU are kept as they are before /flash/post-flash.sh runs"
  r1=$(awk '/^mount_flash\(\) \{$/ {on = 1} on && /^  hades_iommu_lock$/ {print NR; exit}' "$T/fn.sh")
  r2=$(awk '/^mount_flash\(\) \{$/ {on = 1} on && /^  if hades_script_runs post-flash\.sh; then$/ {print NR; exit}' "$T/fn.sh")
  [ -n "$r1" ] && [ -n "$r2" ] && [ "$r1" -lt "$r2" ]
  check "14 the switch before the hook (lines ${r1:-none} and ${r2:-none})" $?

  echo "15. Issue 35 (zablo): the xHCI of the chipset has no driver (xhci_hcd failed with DMA translation): after its group"
  echo "    goes to passthrough it is offered to the drivers again, as the other devices of the group without one; a device"
  echo "    whose driver was let go of is taken by it again, and a bridge is left to its port driver"
  laptop DMA-FQ
  rm "$R/sys/devices/pci0000:00/0000:00:14.0/driver"
  pcidev 0000:00:1c.0 0x060400 0x8086 0x7e38 "" 7
  run 'boot=UUID=2611-1611; disk=; hades_find_disks'
  has "returned 1" && [ "$(cat "$R/sys/kernel/iommu_groups/7/type")" = identity ] &&
    [ -z "$(unbound xhci_pch)" ] && [ "$(bound xhci_tcss)" = 0000:00:0d.0 ] &&
    kmsg "Offered to the drivers again in passthrough: 00:14.0 [8086:7e7d]: no driver took it; 00:14.2 [8086:7e7f]: no driver took it; 00:14.3 [8086:7e40]: no driver took it" &&
    ! kmsg "00:1c.0 [8086:7e38]: no driver"
  check "15 a controller without a driver offered to the drivers again" $?
  # (a file of sysfs keeps no list of what was written to it: here the last name written. With a driver for the shared
  # memory and the Wi-Fi of the group, the xHCI is the only one to offer: it is the last name, and so no bridge or
  # device with a driver was written after it)
  laptop DMA-FQ
  rm "$R/sys/devices/pci0000:00/0000:00:14.0/driver"
  for x in 0000:00:14.2=intel_pmc_ssram 0000:00:14.3=iwlwifi; do
    mkdir -p "$R/sys/bus/pci/drivers/${x#*=}"; : > "$R/sys/bus/pci/drivers/${x#*=}/bind"; : > "$R/sys/bus/pci/drivers/${x#*=}/unbind"
    ln -s "../../../bus/pci/drivers/${x#*=}" "$R/sys/devices/pci0000:00/${x%%=*}/driver"
  done
  pcidev 0000:00:1c.0 0x060400 0x8086 0x7e38 "" 7
  run 'boot=UUID=2611-1611; disk=; hades_find_disks'
  [ "$(cat "$R/sys/bus/pci/drivers_probe" 2>/dev/null)" = 0000:00:14.0 ] && [ "$(bound iwlwifi)" = 0000:00:14.3 ] &&
    kmsg "Offered to the drivers again in passthrough: 00:14.0 [8086:7e7d]: no driver took it" &&
    ! kmsg "00:14.3 [8086:7e40]: no driver"
  check "15a the controller is what is offered, and only it" $?
  laptop DMA-FQ; echo passthrough > "$R/when"
  run 'boot=UUID=2611-1611; disk=; hades_find_disks'
  has "returned 0" && ! grep -q -x 0000:00:14.0 "$R/sys/bus/pci/drivers_probe" 2>/dev/null &&
    [ "$(bound xhci_pch)" = 0000:00:14.0 ]
  check "15b a controller with its driver is taken by it again, not offered to all" $?

  echo "16. The report: a line for each USB device, the first three errors of USB, USB4 (issue 35, an i5-11300H)"
  laptop DMA-FQ; stick
  u=$R/sys/devices/pci0000:00/0000:00:14.0/usb1/1-4
  mkdir -p "$u/1-4:1.0" "$u/1-4:1.1"
  echo 8087 > "$u/idVendor"; echo 0026 > "$u/idProduct"; echo 12 > "$u/speed"; echo e0 > "$u/bDeviceClass"
  echo e0 > "$u/1-4:1.0/bInterfaceClass"; echo e0 > "$u/1-4:1.1/bInterfaceClass"
  ln -s "../../../devices/pci0000:00/0000:00:14.0/usb1/1-4" "$R/sys/bus/usb/devices/1-4"
  ln -s "../../../devices/pci0000:00/0000:00:14.0/usb1/1-4/1-4:1.0" "$R/sys/bus/usb/devices/1-4:1.0"
  pcidev 0000:00:0d.2 0x0c0340 0x8086 0x9a1b
  mkdir -p "$R/sys/module/thunderbolt"
  printf '%s\n' "<3>[    2.100000] usb 1-2: Timeout while waiting for setup device command" \
    "<3>[    2.700000] usb 1-2: device not accepting address 3, error -62" \
    "<3>[    3.300000] usb usb1-port2: unable to enumerate USB device" \
    "<3>[    4.000000] usb 1-2: device descriptor read/64, error -71" > "$R/dmesg"
  run 'boot=UUID=2611-1611; disk=; hades_find_disks'
  has "USB 3-1: 5000 Mb/s, class 00 (interfaces 08), 0951:1666" && has "USB 1-4: 12 Mb/s, class e0, 8087:0026" &&
    has "Kernel log: 0 fault(s) of the IOMMU, 4 error(s) of USB" &&
    has "First error: usb 1-2: Timeout while waiting for setup device command" &&
    has "Error 2: usb 1-2: device not accepting address 3, error -62" &&
    has "Error 3: usb usb1-port2: unable to enumerate USB device" && ! has "error -71" &&
    has "USB4/Thunderbolt: thunderbolt loaded, roles not loaded; NHI: 00:0d.2 [8086:9a1b] no driver" &&
    kmsg "USB 1-4: 12 Mb/s, class e0, 8087:0026"
  check "16a each USB device, three errors, USB4" $?
  o=$(grep -n -E '^(USB controllers|USB 1-4|USB 3-1|Kernel log|First error|Error 2|Error 3|USB4/Thunderbolt|Try:)' "$T/out" | cut -d: -f2 | cut -c1-6 | tr '\n' ' ')
  [ "$o" = "USB co USB 1- USB 3- Kernel First  Error  Error  USB4/T Try " ]
  check "16b in that order, between the USB controllers and what to try ($o)" $?
  for x in 1 2 3 4 5 6 7 8 9; do
    mkdir -p "$R/sys/bus/usb/devices/2-$x"; echo 1d6b > "$R/sys/bus/usb/devices/2-$x/idVendor"
    echo 09 > "$R/sys/bus/usb/devices/2-$x/bDeviceClass"
  done
  run 'boot=UUID=2611-1611; disk=; hades_find_disks'
  [ "$(grep -c -E '^USB [0-9]+-[0-9]+: ' "$T/out")" = 8 ] && has "USB: 3 more device(s)"
  check "16c eight devices at most, and how many more" $?
  laptop DMA-FQ
  run 'boot=UUID=2611-1611; disk=; hades_find_disks'
  has "USB4/Thunderbolt: thunderbolt not loaded, roles not loaded; NHI: none on PCI" && ! grep -q -E '^(USB [0-9]|Error [23])' "$T/out"
  check "16d nothing of it without devices, errors or an NHI" $?

  echo "17. The report: the tables of ACPI that did not load (issue 35, a DSDT whose load stops at an error of its own code)"
  laptop DMA-FQ
  printf '%s\n' "<3>[    0.150771] ACPI Error: No pointer back to namespace node in package (____ptrval____) (20260408/dsargs-301)" \
    "<3>[    0.150779] ACPI Error: AE_AML_INTERNAL, While resolving operands for [Index] (20260408/dswexec-433)" \
    "<3>[    0.151020] ACPI Error: AE_AML_INTERNAL, [DSDT] table load failed (20260408/tbxfload-161)" \
    "<3>[    0.162000] ACPI Error: AE_NOT_FOUND, (SSDT:xh_mtlp4) while loading table (20260408/tbxfload-190)" \
    "<3>[    0.163000] ACPI Error: AE_NOT_FOUND, (SSDT:Cpu0Ist ) while loading table (20260408/tbxfload-190)" \
    "<3>[    0.170000] ACPI Error: 3 table load failures, 20 successful (20260408/tbxfload-208)" \
    "<3>[    1.900000] xhci_hcd 0000:00:14.0: probe with driver xhci_hcd failed with error -12" > "$R/dmesg"
  run 'boot=UUID=2611-1611; disk=; hades_find_disks'
  has "Firmware: ACPI tables that did not load: DSDT (AE_AML_INTERNAL), SSDT:xh_mtlp4 (AE_NOT_FOUND), SSDT:Cpu0Ist (AE_NOT_FOUND)" &&
    has "Without its DSDT the kernel does not know every device of this computer, and some may not work (on some laptops the USB controllers or the internal disk). A BIOS update from the maker of this computer may fix it." &&
    has "First error: xhci_hcd 0000:00:14.0: probe with driver xhci_hcd failed with error -12" &&
    kmsg "Firmware: ACPI tables that did not load: DSDT (AE_AML_INTERNAL)" && kmsg "Without its DSDT"
  check "17a the tables that did not load, the DSDT first, and the word on the BIOS" $?
  o=$(grep -n -E '^(First error|Firmware|Without its DSDT|USB4/Thunderbolt|Try:)' "$T/out" | cut -d: -f2 | cut -c1-6 | tr '\n' ' ')
  [ "$o" = "First  Firmwa Withou USB4/T Try " ]
  check "17b after the errors of USB, before USB4 and what to try ($o)" $?
  laptop DMA-FQ
  printf '%s\n' "<3>[    0.162000] ACPI Error: AE_ALREADY_EXISTS, (SSDT:CpuSsdt) while loading table (20260408/tbxfload-190)" \
    "<3>[    0.170000] ACPI Error: 1 table load failures, 22 successful (20260408/tbxfload-208)" > "$R/dmesg"
  run 'boot=UUID=2611-1611; disk=; hades_find_disks'
  has "Firmware: ACPI tables that did not load: SSDT:CpuSsdt (AE_ALREADY_EXISTS)" && ! has "Without its DSDT"
  check "17c an SSDT alone: named, without the word on the BIOS" $?
  laptop DMA-FQ
  echo "<6>[    0.170000] ACPI: 23 ACPI AML tables successfully acquired and loaded" > "$R/dmesg"
  run 'boot=UUID=2611-1611; disk=; hades_find_disks'
  has "did not find its boot partition" && ! has "Firmware:" && ! has "Without its DSDT"
  check "17d nothing of it when every table loaded" $?
  laptop DMA-FQ
  printf '%s\n' "<3>[    0.150779] ACPI Error: AE_AML_INTERNAL, While resolving operands for [Index] (20260408/dswexec-433)" \
    "<3>[    0.150790] ACPI Error: Aborting method \\_SB.GINF due to previous error (AE_AML_INTERNAL) (20260408/psparse-543)" \
    "<4>[    0.150800] ACPI Warning: Hades: ignoring AE_AML_INTERNAL of a method called while the table loads, continuing table load (20260408/psparse-680)" \
    "<6>[    0.170000] ACPI: 23 ACPI AML tables successfully acquired and loaded" > "$R/dmesg"
  run 'boot=UUID=2611-1611; disk=; hades_find_disks'
  has "Firmware: ACPI tables loaded past 1 error(s) of their own code" && ! has "Firmware: ACPI tables that did not load" &&
    ! has "Without its DSDT" && kmsg "Firmware: ACPI tables loaded past 1 error(s)"
  check "17e the errors that the kernel went past to load a table (linux-9840)" $?

  echo "17. Two disks whose partitions carry the identifiers of /flash and /storage, the PC naming neither: the start"
  echo "    stops, nothing mounted"
  laptop DMA-FQ; stick; second; echo now > "$R/when"
  run 'boot=UUID=2611-1611; disk=UUID=x; hades_find_disks && mount_flash'
  has "stopped: 2 partitions carry the boot partition's UUID=2611-1611 (/dev/sda1 /dev/sdb1), and the PC does not say which of them it started from. Unplug the disks that are not this system, and start again" &&
    ! has "returned" && no_flash_mount
  check "17a two, no word of the PC" $?
  mkdir -p "$R/sys/kernel/security/hades"; echo 1A2B3C4D-0001-4000-8000-0000000000CC > "$R/sys/kernel/security/hades/bootpart"
  run 'boot=UUID=2611-1611; disk=UUID=x; hades_find_disks && mount_flash'
  has "stopped: 2 partitions carry the boot partition's UUID=2611-1611 (/dev/sda1 /dev/sdb1), and the PC does not say which of them it started from (it names 1a2b3c4d-0001-4000-8000-0000000000cc)." &&
    no_flash_mount
  check "17b two, the PC naming a third" $?

  echo "18. The same, the PC started from the second disk's: /flash is that one, /storage the one on its disk"
  echo 1A2B3C4D-0001-4000-8000-00000000BB01 > "$R/sys/kernel/security/hades/bootpart"
  run 'boot=UUID=2611-1611; disk=UUID=x; RUN_FSCK_DISKS=" $boot $disk"; hades_find_disks && mount_flash'
  has "returned 0" && has "boot=/dev/sdb1 disk=/dev/sdb2 fsck=/dev/sdb1 /dev/sdb2" &&
    grep -q -x "mount -o ro,noatime /dev/sdb1 /flash" "$R/calls" &&
    grep -q -x "the storage: /dev/sdb2 (UUID=x, PARTUUID 1a2b3c4d-0002-4000-8000-00000000bb02)" "$R/said"
  check "18 the one the PC started from, the storage on its disk" $?

  echo "19. One /flash, two partitions with the identifier of /storage, neither on its disk: the start stops; one"
  echo "    alone on another disk is the storage (the storage may be on a disk of its own)"
  laptop DMA-FQ; stick; second; echo now > "$R/when"
  sed -i '/sda2\|sdb1/d' "$R/blkid"
  echo '/dev/sdc1: UUID="x" TYPE="ext4"' >> "$R/blkid"
  partition sdc 1 1a2b3c4d-0002-4000-8000-00000000cc01
  run 'boot=UUID=2611-1611; disk=UUID=x; hades_find_disks && mount_flash'
  has "stopped: 2 partitions carry the storage's UUID=x (/dev/sdb2 /dev/sdc1), 0 of them on the disk of the boot partition. Unplug the disks that are not this system, and start again" &&
    no_flash_mount
  r1=$?
  sed -i '/sdc1/d' "$R/blkid"
  run 'boot=UUID=2611-1611; disk=UUID=x; hades_find_disks && mount_flash'
  has "returned 0" && has "boot=/dev/sda1 disk=/dev/sdb2 "
  r2=$?
  [ $r1 = 0 ] && [ $r2 = 0 ]
  check "19 two storages not on the disk of /flash, one storage elsewhere ($r1 $r2)" $?

  echo "20. A second USB disk with a copy, its disk not there yet when the stick is found: looked for again once it is"
  echo "    (the start stops); one that never gets its disk is waited for $((2)) s, said, and the start goes on"
  laptop DMA-FQ; stick; second late; echo now > "$R/when"
  run 'boot=UUID=2611-1611; disk=UUID=x; hades_find_disks && mount_flash'
  has "stopped: 2 partitions carry the boot partition's UUID=2611-1611 (/dev/sda1 /dev/sdb1)" && [ "$(sleeps)" = 0.2 ]
  r1=$?
  laptop DMA-FQ; stick; second late; echo now > "$R/when"; rm -f "$R/on-sleep"
  run 'boot=UUID=2611-1611; disk=UUID=x; hades_find_disks && mount_flash'
  has "returned 0" && has "boot=/dev/sda1 disk=/dev/sda2 " && [ "$(sleeps)" = 2 ] &&
    kmsg "LibreELEC Hades: not every USB mass storage device has its disk after 2 s: the partitions that are there decide which is the boot partition"
  r2=$?
  [ $r1 = 0 ] && [ $r2 = 0 ]
  check "20 the USB disks waited for ($r1 $r2)" $?

  echo "20b. The same copy, its disk there when the stick is found and its partition table still being read by the"
  echo "     kernel (0.2 s; it cannot be opened until then): looked for again once its partitions are there, and the"
  echo "     start stops; the same with a disk that can be opened before the kernel has begun that read"
  laptop DMA-FQ; stick; second unread 200000; echo now > "$R/when"
  run 'boot=UUID=2611-1611; disk=UUID=x; hades_find_disks && mount_flash'
  has "stopped: 2 partitions carry the boot partition's UUID=2611-1611 (/dev/sda1 /dev/sdb1)" && ! has "returned" &&
    [ "$(sleeps)" = 0.3 ]
  r1=$?; t1=$(sleeps)
  laptop DMA-FQ; stick; second unscanned 100000; echo now > "$R/when"
  run 'boot=UUID=2611-1611; disk=UUID=x; hades_find_disks && mount_flash'
  has "stopped: 2 partitions carry the boot partition's UUID=2611-1611 (/dev/sda1 /dev/sdb1)" && ! has "returned" &&
    [ "$(sleeps)" = 0.2 ]
  r2=$?; t2=$(sleeps)
  [ $r1 = 0 ] && [ $r2 = 0 ]
  check "20b a copy whose partitions the kernel has not read yet ($r1 $t1 s, $r2 $t2 s)" $?

  F='boot=UUID=2611-1611; disk=UUID=x; RUN_FSCK_DISKS=" $boot $disk"; hades_find_disks && mount_flash'
  echo "21. A USB disk of films whose disk comes 0.3 s after the stick is found: the start goes on at the look after,"
  echo "    not a whole second later"
  laptop DMA-FQ; stick; films at 300000; echo now > "$R/when"
  run "$F"
  has "returned 0" && has "boot=/dev/sda1 disk=/dev/sda2 " && [ "$(sleeps)" = 0.4 ] && [ ! -s "$R/kmsg" ]
  got=$?
  took=$(sleeps)
  check "21 the USB disks looked at every tenth of a second ($took s)" $got

  echo "21b. A card reader without a card (its disk there, without a medium): not waited for"
  laptop DMA-FQ; stick; films empty; echo now > "$R/when"
  run "$F"
  has "returned 0" && has "boot=/dev/sda1 disk=/dev/sda2 " && [ "$(sleeps)" = 0.1 ] && [ ! -s "$R/kmsg" ]
  got=$?
  took=$(sleeps)
  check "21b a disk without a medium ($took s)" $got

  echo "22. Installed on an NVMe that the firmware names, a USB disk of films still without its disk: nothing waited"
  echo "    for, /flash and /storage of the NVMe"
  laptop DMA-FQ; nvme; films never; bootpart 1A2B3C4D-0001-4000-8000-0000000000C1; echo now > "$R/when"
  run "$F"
  has "returned 0" && [ "$(sleeps)" = 0 ] && has "boot=/dev/nvme0n1p1 disk=/dev/nvme0n1p2 fsck=/dev/nvme0n1p1 /dev/nvme0n1p2" &&
    ! grep -q 'not every USB' "$R/kmsg"
  got=$?
  took=$(sleeps)
  check "22 a partition of a disk of the PC that the firmware names ($took s)" $got

  echo "23. The same NVMe, the firmware naming another partition, or none (a BIOS start): the USB disks waited for, as"
  echo "    before"
  laptop DMA-FQ; nvme; films never; bootpart 1A2B3C4D-0001-4000-8000-0000000000EE; echo now > "$R/when"
  run "$F"
  has "returned 0" && [ "$(sleeps)" = 2 ] && has "boot=/dev/nvme0n1p1 disk=/dev/nvme0n1p2 " && grep -q 'not every USB' "$R/kmsg"
  r1=$?
  laptop DMA-FQ; nvme; films never; echo now > "$R/when"
  run "$F"
  has "returned 0" && [ "$(sleeps)" = 2 ] && has "boot=/dev/nvme0n1p1 disk=/dev/nvme0n1p2 "
  r2=$?
  [ $r1 = 0 ] && [ $r2 = 0 ]
  check "23 not named by the firmware: waited for ($r1 $r2)" $?

  echo "24. A USB disk without removable media that the firmware names (the stick): the other USB disks waited for"
  laptop DMA-FQ; stick; echo 0 > "$R/sys/block/sda/removable"; films never
  bootpart 1A2B3C4D-0001-4000-8000-00000000AA01; echo now > "$R/when"
  run "$F"
  has "returned 0" && [ "$(sleeps)" = 2 ] && has "boot=/dev/sda1 disk=/dev/sda2 "
  got=$?
  took=$(sleeps)
  check "24 a disk on USB is waited for ($took s)" $got

  echo "25. A SATA disk of the PC that the firmware names: nothing waited for; the same disk saying it has removable"
  echo "    media (a hot-swap bay): waited for"
  laptop DMA-FQ; sata 0; films never; bootpart 1a2b3c4d-0001-4000-8000-0000000000d1; echo now > "$R/when"
  run "$F"
  has "returned 0" && [ "$(sleeps)" = 0 ] && has "boot=/dev/sdc1 disk=/dev/sdc2 "
  r1=$?
  laptop DMA-FQ; sata 1; films never; bootpart 1a2b3c4d-0001-4000-8000-0000000000d1; echo now > "$R/when"
  run "$F"
  has "returned 0" && [ "$(sleeps)" = 2 ] && has "boot=/dev/sdc1 disk=/dev/sdc2 "
  r2=$?
  [ $r1 = 0 ] && [ $r2 = 0 ]
  check "25 SATA, fixed and removable ($r1 $r2)" $?

  echo "26. The NVMe that the firmware names without a storage, the storage on a USB disk: the USB disks waited for"
  echo "    before the storage is chosen"
  laptop DMA-FQ; nvme; sed -i '/nvme0n1p2/d' "$R/blkid"; second; sed -i '/sdb1/d' "$R/blkid"; films never
  bootpart 1A2B3C4D-0001-4000-8000-0000000000C1; echo now > "$R/when"
  run "$F"
  has "returned 0" && [ "$(sleeps)" = 2 ] && has "boot=/dev/nvme0n1p1 disk=/dev/sdb2 "
  got=$?
  took=$(sleeps)
  check "26 a storage on another disk: waited for ($took s)" $got

  echo "27. The NVMe that the firmware names and a USB disk whose partition carries its PARTUUID too, both there: the"
  echo "    start stops, as before"
  laptop DMA-FQ; nvme; stick; films now
  printf '%s\n' '/dev/nvme0n1p1: LABEL="LIBREELEC" UUID="2611-1611" TYPE="vfat"' '/dev/nvme0n1p2: LABEL="STORAGE" UUID="x" TYPE="ext4"' >> "$R/blkid"
  printf 'MAJOR=8\nPARTN=1\nPARTUUID=1a2b3c4d-0001-4000-8000-0000000000c1\n' > "$R/sys/class/block/sda1/uevent"
  bootpart 1A2B3C4D-0001-4000-8000-0000000000C1; echo now > "$R/when"
  run "$F"
  has "stopped: 2 partitions carry the boot partition's UUID=2611-1611" && ! has "returned"
  check "27 a copy of the PARTUUID on a USB disk: stops" $?

  G='boot=UUID=2611-1611; disk=UUID=x; RUN_FSCK_DISKS=" $boot $disk"; hades_find_disks && hades_drive_gate && mount_flash'
  # a copy of the stick on sdb that root wrote: its identifiers, and its PARTUUIDs too
  clone() { second; partition sdb 1 1a2b3c4d-0001-4000-8000-00000000aa01; partition sdb 2 1a2b3c4d-0002-4000-8000-00000000aa02; }
  echo "28. The secret of the drive: the stick proves it, a copy of it on sdb (its identifiers and PARTUUIDs), a USB disk"
  echo "    of films that never gets its disk: the stick at once, nothing waited for, nothing stopped; also with the copy"
  echo "    first, and with the PC naming the PARTUUID that both carry"
  laptop DMA-FQ; stick; clone; films never; drive 1 sda2; echo now > "$R/when"
  run "$G"
  has "returned 0" && [ "$(sleeps)" = 0 ] && has "boot=/dev/sda1 disk=/dev/sda2 fsck=/dev/sda1 /dev/sda2" && has "how=proven" &&
    grep -q -F "the drive is proven: its storage /dev/sda2 (PARTUUID 1a2b3c4d-0002-4000-8000-00000000aa02) holds its secret" "$R/said"
  r1=$?
  laptop DMA-FQ; stick; clone; films never; drive 1 sda2; echo now > "$R/when"
  { grep sdb "$R/blkid"; grep sda "$R/blkid"; } > "$R/blkid.new"; mv "$R/blkid.new" "$R/blkid"
  bootpart 1A2B3C4D-0001-4000-8000-00000000AA01
  run "$G"
  has "returned 0" && [ "$(sleeps)" = 0 ] && has "boot=/dev/sda1 disk=/dev/sda2 " && has "how=proven"
  r2=$?
  [ $r1 = 0 ] && [ $r2 = 0 ]
  check "28 the drive that proves its secret, a copy there ($r1 $r2)" $?

  echo "29. The same, a second drive of this PC that proves a drive too (an NVMe with identifiers of its own): the USB"
  echo "    disks waited for, then the stick, not a stop"
  laptop DMA-FQ; stick; clone; films never; nvme
  printf '%s\n' '/dev/sda1: LABEL="LIBREELEC" UUID="2611-1611" TYPE="vfat"' '/dev/sda2: LABEL="STORAGE" UUID="x" TYPE="ext4"' \
    '/dev/sdb1: LABEL="LIBREELEC" UUID="2611-1611" TYPE="vfat"' '/dev/sdb2: LABEL="STORAGE" UUID="x" TYPE="ext4"' \
    '/dev/nvme0n1p1: LABEL="LIBREELEC" UUID="7E57-0001" TYPE="vfat"' '/dev/nvme0n1p2: LABEL="STORAGE" UUID="z" TYPE="ext4"' > "$R/blkid"
  drive 2 sda2 nvme0n1p2; echo now > "$R/when"
  run "$G"
  has "returned 0" && [ "$(sleeps)" = 2 ] && has "boot=/dev/sda1 disk=/dev/sda2 " && has "how=proven"
  got=$?; took=$(sleeps)
  check "29 another drive that proves: the wait, then the drive ($took s)" $got

  echo "30. Two partitions prove it (a copy made with dd carries the secret too): as before, the start stops"
  laptop DMA-FQ; stick; clone; drive 1 sda2 sdb2; echo now > "$R/when"
  run "$G"
  has "stopped: 2 partitions carry the boot partition's UUID=2611-1611 (/dev/sda1 /dev/sdb1)" && ! has "returned"
  r1=$?
  bootpart 1A2B3C4D-0001-4000-8000-00000000AA01
  run "$G"
  has "stopped: 2 partitions carry the boot partition's UUID=2611-1611" && ! has "returned"
  r2=$?
  [ $r1 = 0 ] && [ $r2 = 0 ]
  check "30 two that prove it: a stop ($r1 $r2)" $?

  echo "31. A list with entries, the stick proving nothing: without Secure Boot as before; with it, a person at the"
  echo "    computer allows it (the screen says what the drive is, and hades-ask asks), or the start stops"
  laptop DMA-FQ; stick; drive 1; echo now > "$R/when"
  run "$G"
  has "returned 0" && has "boot=/dev/sda1 disk=/dev/sda2 " && has "how=chosen" && ! has "asked " &&
    grep -q -F "taken as before, and given a secret before the seal" "$R/said"
  r1=$?
  laptop DMA-FQ; stick; drive 1; sb; yes_; echo now > "$R/when"
  run "$G"
  has "returned 0" && has "how=confirmed" &&
    has "LibreELEC Hades cannot tell that this drive is the one this computer started before: its storage /dev/sda2 does not prove it" &&
    has "  Disk: Kingston DataTraveler 3.0, serial number 60A44C413B1AF2B0, 31.1 GB (sda, USB)" &&
    has "  Boot partition: /dev/sda1 (PARTUUID 1a2b3c4d-0001-4000-8000-00000000aa01)" &&
    has "  Storage: /dev/sda2 (PARTUUID 1a2b3c4d-0002-4000-8000-00000000aa02)" &&
    has "If this is your LibreELEC Hades, allow it below. If you did not connect this drive, unplug it now. Nothing on it" &&
    has "runs before a yes." && [ "$(grep '^asked ' "$T/out")" = "asked 3 once" ] && grep -q -x "mount -o ro,noatime /dev/sda1 /flash" "$R/calls"
  r2=$?
  laptop DMA-FQ; stick; drive 1; sb; echo now > "$R/when"
  run "$G"
  has "stopped: nobody allowed at the computer the start of a drive that this computer cannot tell is its own (its storage /dev/sda2 does not prove it" &&
    has "If it is your LibreELEC Hades, start again and allow it when asked; if it is not, unplug it and start again" &&
    ! has "returned" && no_flash_mount && [ "$(sleeps)" = 0.1 ]
  r3=$?
  [ $r1 = 0 ] && [ $r2 = 0 ] && [ $r3 = 0 ]
  check "31 a drive that proves nothing ($r1 $r2 $r3)" $?

  echo "32. Secure Boot and a list with entries, a boot partition over the network: asked every time, and said why"
  laptop DMA-FQ; drive 1; sb; yes_
  run 'boot=NFS=10.0.0.1:/srv; disk=NFS=10.0.0.1:/st; hades_find_disks && hades_drive_gate && mount_flash'
  has "returned 0" && has "how=asked" &&
    has "cannot tell that this drive is the one this computer started before: its boot partition or its storage is not a partition of this computer (boot=NFS=10.0.0.1:/srv disk=NFS=10.0.0.1:/st): a start from there cannot be proven, and is asked for every time." &&
    grep -q -x "mount_part NFS=10.0.0.1:/srv /flash ro,noatime" "$R/calls"
  check "32 a start that cannot be proven" $?

  echo "33. Secure Boot and a list without entries (another system can delete it): asked, with why; without Secure Boot"
  echo "    as before; no list (no EFI variables): nothing asked, of a person or of the kernel but the list"
  laptop DMA-FQ; stick; drive 0; sb; echo now > "$R/when"
  run "$G"
  has "stopped: nobody allowed at the computer the start of a drive that this computer cannot tell is its own (this computer keeps no list yet of the drives that it starts (or it was deleted). This is asked once)" &&
    ! has "returned" && no_flash_mount
  r1=$?
  laptop DMA-FQ; stick; drive 0; sb; yes_; echo now > "$R/when"
  run "$G"
  has "returned 0" && has "how=confirmed"
  r3=$?
  laptop DMA-FQ; stick; drive 0; echo now > "$R/when"
  run "$G"
  has "returned 0" && has "how=chosen" && ! has "asked "
  r4=$?
  laptop DMA-FQ; stick; sb; echo now > "$R/when"
  run "$G"
  has "returned 0" && has "how=" && ! has "how=c" && ! has "asked " && [ "$(grep -c . "$R/drive-orders")" = 1 ] &&
    grep -q -x entries "$R/drive-orders"
  r2=$?
  [ $r1 = 0 ] && [ $r2 = 0 ] && [ $r3 = 0 ] && [ $r4 = 0 ]
  check "33 no entries, no list ($r1 $r2 $r3 $r4)" $?

  echo "34. Secure Boot, the storage proving the drive on another disk than the boot partition: asked every time"
  laptop DMA-FQ; stick; second; sed -i '/sda2\|sdb1/d' "$R/blkid"; drive 1 sdb2; sb; yes_; echo now > "$R/when"
  run "$G"
  has "returned 0" && has "boot=/dev/sda1 disk=/dev/sdb2 " && has "how=asked" &&
    has "its boot partition /dev/sda1 is not on the disk of its storage /dev/sdb2: a start from there cannot be proven, and is asked for every time"
  check "34 a storage on a disk of its own" $?

  echo "35. The kernel is asked about partitions only (it reads one only with the PARTUUID of an entry), each once"
  laptop DMA-FQ; stick; clone; nvme
  printf '%s\n' '/dev/sda1: LABEL="LIBREELEC" UUID="2611-1611" TYPE="vfat"' '/dev/sda2: LABEL="STORAGE" UUID="x" TYPE="ext4"' >> "$R/blkid"
  mkdir -p "$R/sys/class/block/sda" "$R/sys/class/block/nvme0n1"; echo 8:90 > "$R/sys/class/block/sda/dev"
  echo 259:0 > "$R/sys/class/block/nvme0n1/dev"
  drive 1 sda2; echo now > "$R/when"
  run "$G"
  q=$(sed -n 's/^check //p' "$R/drive-orders" | sort | tr '\n' ' ')
  w=$(for p in "$R"/sys/class/block/*; do [ -e "$p/partition" ] && cat "$p/dev"; done | sort | tr '\n' ' ')
  has "returned 0" && [ -n "$q" ] && [ "$q" = "$w" ] && [ "$(sed -n 's/^check //p' "$R/drive-orders" | sort | uniq -d)" = "" ]
  check "35 partitions only, once each ($q)" $?

  echo "36. A list that the kernel has and cannot read (linux-9931: entries unreadable), asked for three times: with"
  echo "    Secure Boot, asked at the computer, and it says why; without it, as before; read at the second time, as a"
  echo "    list that reads; no EFI variables (entries no-efi): as before, nothing asked of the kernel but the list"
  laptop DMA-FQ; stick; drive unreadable sda2; sb; yes_; echo now > "$R/when"
  run "$G"
  has "returned 0" && has "how=confirmed" &&
    has "LibreELEC Hades cannot tell that this drive is the one this computer started before: the list of the drives that this computer starts (its EFI variable HadesDrives) cannot be read." &&
    [ "$(grep -c -x entries "$R/drive-orders")" = 3 ] &&
    grep -q -F "cannot be read, three times" "$R/said"
  r1=$?
  laptop DMA-FQ; stick; drive unreadable sda2; sb; echo now > "$R/when"
  run "$G"
  has "stopped: nobody allowed at the computer the start of a drive that this computer cannot tell is its own (the list of the drives that this computer starts" &&
    ! has "returned" && no_flash_mount
  r2=$?
  laptop DMA-FQ; stick; drive unreadable sda2; echo now > "$R/when"
  run "$G"
  has "returned 0" && has "how=" && ! has "how=c" && ! has "asked " && ! grep -q '^check ' "$R/drive-orders" &&
    grep -q -F "cannot be read: without Secure Boot, the drive is taken as before" "$R/said"
  r3=$?
  laptop DMA-FQ; stick; drive 1 sda2; echo 1 > "$R/drive-unreadable"; sb; echo now > "$R/when"
  run "$G"
  has "returned 0" && has "how=proven" && ! has "asked " && [ "$(grep -c -x entries "$R/drive-orders")" = 2 ]
  r4=$?
  laptop DMA-FQ; stick; drive no-efi; sb; echo now > "$R/when"
  run "$G"
  has "returned 0" && has "how=" && ! has "how=c" && ! has "asked " && [ "$(grep -c . "$R/drive-orders")" = 1 ]
  r5=$?
  [ $r1 = 0 ] && [ $r2 = 0 ] && [ $r3 = 0 ] && [ $r4 = 0 ] && [ $r5 = 0 ]
  check "36 a list that cannot be read ($r1 $r2 $r3 $r4 $r5)" $?

  echo "37. What the kernel said of a partition is kept for its disk (its sequence number): the stick proves it, then a"
  echo "    medium is put in its place (same name, a new number) that does not: asked about again, and with Secure Boot"
  echo "    asked at the computer; the same disk is asked about once; a disk without a number, every time"
  laptop DMA-FQ; stick; drive 1 sda2; echo now > "$R/when"
  run "hades_drive_check /dev/sda2; echo \"is1=\$HADES_DRIVE_IS\"; hades_drive_check /dev/sda2; echo 9 > $R/sys/block/sda/diskseq; : > $R/drive-proven; hades_drive_check /dev/sda2; echo \"is2=\$HADES_DRIVE_IS\""
  has "is1=proven" && has "is2=none" && [ "$(grep -c '^check ' "$R/drive-orders")" = 2 ]
  r1=$?
  laptop DMA-FQ; stick; drive 1 sda2; sb; echo now > "$R/when"
  run "boot=UUID=2611-1611; disk=UUID=x; RUN_FSCK_DISKS=\" \$boot \$disk\"; hades_find_disks && { echo 9 > $R/sys/block/sda/diskseq; : > $R/drive-proven; } && hades_drive_gate && mount_flash"
  has "stopped: nobody allowed at the computer the start of a drive that this computer cannot tell is its own (its storage /dev/sda2 does not prove it" &&
    ! has "returned"
  r2=$?
  laptop DMA-FQ; stick; drive 1 sda2; sb; echo now > "$R/when"
  run "boot=UUID=2611-1611; disk=UUID=x; RUN_FSCK_DISKS=\" \$boot \$disk\"; hades_find_disks && hades_drive_gate && mount_flash"
  has "returned 0" && has "how=proven"
  r3=$?
  laptop DMA-FQ; stick; drive 1 sda2; rm "$R/sys/block/sda/diskseq"; echo now > "$R/when"
  run "hades_drive_check /dev/sda2; hades_drive_check /dev/sda2; echo \"is=\$HADES_DRIVE_IS\""
  has "is=proven" && [ "$(grep -c '^check ' "$R/drive-orders")" = 2 ]
  r4=$?
  [ $r1 = 0 ] && [ $r2 = 0 ] && [ $r3 = 0 ] && [ $r4 = 0 ]
  check "37 a medium put in the place of the drive ($r1 $r2 $r3 $r4)" $?

  echo "38. The space for films of the disk (its partition named hades-films, which any program may write) with the"
  echo "    identifiers of the boot partition and of the storage in it: never taken for them, there or not"
  laptop DMA-FQ; stick; partition sda 3 1a2b3c4d-0003-4000-8000-00000000aa03
  echo PARTNAME=hades-films >> "$R/sys/class/block/sda3/uevent"
  printf '%s\n' '/dev/sda3: LABEL="LIBREELEC" UUID="2611-1611" TYPE="vfat"' '/dev/sda3: LABEL="STORAGE" UUID="x" TYPE="ext4"' >> "$R/blkid"
  echo now > "$R/when"
  run 'boot=UUID=2611-1611; disk=UUID=x; hades_find_disks && mount_flash'
  has "returned 0" && has "boot=/dev/sda1 disk=/dev/sda2 "
  r1=$?
  sed -i '/sda1/d' "$R/blkid"
  run 'boot=UUID=2611-1611; disk=UUID=x; hades_find_disks && mount_flash'
  ! has "returned 0" && ! has "boot=/dev/sda3" && no_flash_mount
  r2=$?
  [ $r1 = 0 ] && [ $r2 = 0 ]
  check "38 the space for films is not the system ($r1 $r2)" $?
}

echo "init: $INIT"
"$T/bb/sh" -n "$INIT" || { echo "the busybox finds a syntax error in the init"; exit 1; }
cases "$INIT"
TREE_FAILS=$FAILS
echo "$TREE_FAILS check(s) failed"

# mutation <n> <what> <sed program>: the init with one rule taken out must fail a check
boot_baseline || exit 1
boot_cases() {
  local R=$T/root
  boot_change "$INIT" "$3" || return 2
  cases "$T/changed"
  return 0
}

mutation 1 "no step on a fault of the IOMMU before the whole wait" 's/^      if hades_usb_faulted && \[ \$n -ge \$HADES_FLASH_FAULT_WAIT \]; then$/      if false; then/'
mutation 2 "no step after the wait" 's/^      elif \[ \$n -ge \$HADES_FLASH_WAIT \]; then$/      elif false; then/'
mutation 3 "a controller of Renesas taken out" 's/^        0x1912\/0x0c03\*) why=/        0xffff\/0x0c03*) why=/'
mutation 4 "a group with graphics taken out" 's/^        \*\/0x03\*) \[ -e /        *\/0xzz*) [ -e /'
mutation 5 "the driver of a bridge let go of" 's/^        0x0604\* | 0x0609\*) continue ;;$/        0xzzzz) continue ;;/'
mutation 6 "the drivers not taken again" 's/^    for x in \$took; do$/    for x in ; do/'
mutation 7 "the wait not begun again after the step" 's/^          n=0$/          :/'
mutation 8 "a group in passthrough already counted as translated" 's/^      DMA | DMA-FQ) echo "\$d" ;;$/      *) echo "$d" ;;/'
mutation 9 "no report before the shell" 's/^      hades_flash_report "\$id" "\$t0" "no partition carries \$id"$/      :/'
mutation 10 "the boot partition by its file system not looked for" '0,/^    UUID=\* | LABEL=\*) ;;$/s//    NONE=*) ;;/'
mutation 11 "any line of the IOMMU with the word fault counted as a fault" 's/|IO_PAGE_FAULT|iommu fault'"'"'$/|[Ii][Oo][Mm][Mm][Uu].*[Ff]ault'"'"'/'
mutation 12 "the level of each line of dmesg kept" 's/^  log=\$(hades_boot_klog | sed -e '"'"'s\/^<\[0-9\]\*>\/\/'"'"' /  log=$(hades_boot_klog | sed /'
mutation 13 "the groups of the IOMMU not kept as they are" 's/^  hades_iommu_lock$/  :/'
mutation 15 "the step at once on a fault of the IOMMU, the drive not waited for" 's/^      if hades_usb_faulted && \[ \$n -ge \$HADES_FLASH_FAULT_WAIT \]; then$/      if hades_usb_faulted; then/'
mutation 14 "what mount said not shown when the partition is there" 's/^    \*" \${1#\*=}"\*) \[ -n /    *NONE*) [ -n /'
mutation 16 "the groups of the IOMMU kept as they are only after the hook" '/^  hades_iommu_lock$/d; s#^  if hades_script_runs post-flash\.sh; then$#  if hades_script_runs post-flash.sh; then\n    . $HADES_SCRIPT\n  fi\n  hades_iommu_lock\n  if false; then#'
mutation 18 "no line for each USB device" 's/^    hades_boot_say "USB \$f: /    : "USB $f: /'
mutation 19 "only the first error of USB" 's/^  for x in 2 3; do$/  for x in ; do/'
mutation 20 "no line of USB4" 's/^  hades_boot_say "USB4\/Thunderbolt: /  : "USB4\/Thunderbolt: /'
mutation 21 "no limit to the lines of the devices" 's/^    \[ \$n -le 8 \] || continue$/    :/'
mutation 22 "no report when the partition found does not mount" 's/^      hades_flash_report "\$HADES_FLASH_ID" "\$HADES_FIND_T0" "\$out"$/      :/'
mutation 23 "found before every USB disk is there" 's/^      hades_usb_disks_settled \&\& break$/      break/'
mutation 24 "two partitions with the boot partition's identifier: no stop" 's/^  if \[ \$n -gt 1 \]; then$/  if false; then/'
mutation 25 "the partition that the PC started from not compared" 's/^      \[ -n "\$bp" \] \&\& \[ "\$(hades_partuuid "\$d")" = "\$bp" \] \&\& /      [ -n "$bp" ] \&\& /'
mutation 26 "the storage not on the disk of the boot partition" '/^hades_storage_choose() {$/,/^}$/s/^    \[ "\$(hades_disk_of_part "\$d")" = "\$fd" \] \&\& /    true \&\& /'
mutation 27 "two storages: no stop" 's/^  \[ \$rc = 2 \] \&\& hades_stop /  [ $rc = 2 ] \&\& : /'
mutation 28 "the identifier in one letter case" 's/^  want=\$(echo "\${1#\*=}" | tr '"'"'A-Z'"'"' '"'"'a-z'"'"')$/  want=${1#*=}/'
mutation 29 "the storage not looked for by its file system" '0,/^    UUID=\* | LABEL=\*) ;;$/!s/^    UUID=\* | LABEL=\*) ;;$/    NONE=*) ;;/'
mutation 17 "a device without a driver not offered to the drivers again in passthrough" 's/^        echo "\${x##\*\/}" 2>\/dev\/null >"\$HADES_BOOT_SYS\/bus\/pci\/drivers_probe"$/        :/'
mutation 30 "no line of the tables of ACPI that did not load" 's/^    hades_boot_say "Firmware: ACPI tables that did not load: /    : "Firmware: ACPI tables that did not load: /'
mutation 31 "the word on the BIOS for any table" 's/^      "DSDT ("\*) hades_boot_say "Without its DSDT /      *) hades_boot_say "Without its DSDT /'
mutation 32 "the SSDTs not named" 's/^    -e '"'"'s\/\.\*ACPI Error: (AE_\[A-Z0-9_\]+), \\(/    -e '"'"'s\/NONE(AE_[A-Z0-9_]+), \\(/'
mutation 33 "the errors gone past not said" 's/^  \[ "\$ign" -gt 0 \] && hades_boot_say /  [ "$ign" -gt 0 ] \&\& : /'
mutation 34 "the disks looked at once a second" 's/^HADES_FIND_TICK=100000$/HADES_FIND_TICK=1000000/; s/^HADES_FIND_TICKS=10$/HADES_FIND_TICKS=1/'
mutation 35 "the second after the step counted a second late" '/^        k=0$/d'
mutation 36 "no boot partition goes without waiting for the USB disks" 's/^      \[ \$rc = 0 \] \&\& hades_flash_internal \&\& { fast=yes; break; }$/      :/'
mutation 37 "a partition that the firmware does not name goes without waiting" 's/^  \[ -n "\$bp" \] \&\& \[ "\$(hades_partuuid "\$HADES_FLASH_DEV")" = "\$bp" \] || return 1$/  :/'
mutation 38 "a disk on USB goes without waiting" '/^    \*\/usb\[0-9\]\*) return 1 ;;$/d'
mutation 39 "a disk with removable media goes without waiting" 's/^    sd\*) \[ "\$(cat "\$HADES_BOOT_SYS\/block\/\$d\/removable" 2>\/dev\/null)" = 0 \] ;;$/    sd*) return 0 ;;/'
mutation 40 "a storage on another disk taken without waiting" '/^hades_storage_on_flash_disk() {$/,/^}$/s/^    \[ "\$(hades_disk_of_part "\$d")" = "\$fd" \] \&\& /    true \&\& /'
mutation 41 "the drive that proves its secret not taken at once" 's/^        \[ "\$HADES_DRIVE_ALL" = "\$HADES_STORAGE_DEV" \] \&\& { fast=drive; break; }$/        :/'
mutation 42 "the other partitions of the PC not looked at before" 's/^        \[ "\$HADES_DRIVE_ALL" = "\$HADES_STORAGE_DEV" \] \&\& /        true \&\& /'
mutation 43 "the drive that proves it not taken after the wait" 's/^  if \[ "\$fast" != drive \] \&\& ! { \[ -n "\$dsid" \] \&\& hades_drive_pick "\$dsid" "\$id"; }; then$/  if [ "$fast" != drive ]; then/'
mutation 44 "two that prove it: the first taken" '/^hades_drive_pick() {$/,/^}$/s/^  \[ \$k = 1 \] || return 1$/  [ $k -ge 1 ] || return 1/'
mutation 45 "a drive that proves nothing started without a yes" 's/^  if hades_drive_confirm "\$f" "\$s" "\$why"; then$/  if true; then/'
mutation 46 "what hades-ask answers not looked at" 's/^  hades-ask \$HADES_DRIVE_ASK once$/  hades-ask $HADES_DRIVE_ASK once; true/'
mutation 47 "a boot partition on another disk than its storage taken as proven" 's/^    elif \[ "\$(hades_disk_of_part "\$f")" != "\$(hades_disk_of_part "\$s")" \]; then$/    elif false; then/'
mutation 48 "Secure Boot not asked about" 's/^  if \[ "\$HADES_DRIVE_SB" != yes \]; then$/  if true; then/'
mutation 49 "a list without entries not asked about" 's/^  if \[ "\$HADES_DRIVE_SB" != yes \]; then$/  if [ "$HADES_DRIVE_SB" != yes ] || [ "$HADES_DRIVE_N" = 0 ]; then/'
mutation 50 "the kernel asked about whole disks too" 's/^    \[ -e "\$d\/partition" \] || continue$/    [ -e "$d\/dev" ] || continue/'
mutation 51 "a USB disk taken for there before the kernel has read its partitions" 's/^      \[ "\$(cat "\$b\/size" 2>\/dev\/null)" = 0 \] || (: <"\$HADES_BOOT_DEV\/\${b##\*\/}") 2>\/dev\/null || rc=1$/      :/'
mutation 52 "no look after the one that finds them all" 's/^  \[ "\$seen" = "\$HADES_USB_SEEN" \] || rc=1$/  :/'
mutation 53 "a disk without a medium waited for" 's/^      \[ "\$(cat "\$b\/size" 2>\/dev\/null)" = 0 \] || /      [ "$(cat "$b\/size" 2>\/dev\/null)" = none ] || /'
mutation 54 "a list that cannot be read taken for no list" 's/^    "entries unreadable")$/    "entries never")/'
mutation 55 "a list that cannot be read not asked for again" 's/^    \[ "\$a" = "entries unreadable" \] \&\& \[ \$try -lt 2 \] || break$/    break/'
mutation 56 "what the kernel said kept by the name of the partition only" 's/^  \[ -n "\$q" \] \&\& k="\$p@\$q"$/  k=$p/'
mutation 57 "the space for films taken for the system" 's/^    hades_films_is "\$d" || echo "\$d"$/    echo "$d"/'
boot_finish flash || exit 2
[ $TREE_FAILS = 0 ] && [ $MUT_MISSED = 0 ] && [ $NOTRUN = 0 ] && { echo "FLASH PASSED"; exit 0; }
[ $TREE_FAILS = 0 ] && [ $MUT_MISSED = 0 ] && { echo "FLASH PASSED, BUT $NOTRUN CHECK(S) NOT RUN"; exit 1; }
echo "FLASH FAILED: $TREE_FAILS check(s) of the init failed, $MUT_MISSED mutation(s) not caught"
exit 1
