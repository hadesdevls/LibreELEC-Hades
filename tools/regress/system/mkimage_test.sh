#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Host test of scripts/mkimage, the last step of "make image": an image of the Generic project made from small
# stand-ins of the kernel and the system, with the tools of a LibreELEC build folder (read only), each run into a folder
# of its own. A run that goes well must end with status 0 and an image that is what it says: its archive whole and its
# checksum right, its partition table with the two partitions where they belong (the first one bootable), the kernel,
# the system and the menus on its boot partition, the marks of the first start in its storage, the virtual appliance
# with its two files, and VERSION.TXT, which says the version of that system, or nothing where the build has none. And a run where one step fails (each tool in its turn, through a stand-in that fails
# at that call; a partition table that does not name the partitions that were written; a slot of a wrong size; an
# archive cut short) must end with an error and leave nothing made under the name of the image, also where an earlier
# run left an image, an archive and checksums under the same names.
#
# Usage: mkimage_test.sh <build folder> <mkimage> <tree>
# <tree>: a folder with projects/Generic/config/ovf.template and packages/sysutils/hades-update-channel/scripts
# One line per check, "  ok   <check>" or "  FAIL <check>", and "MKIMAGE: <n> checks passed, <f> failed". Exit 0 when
# every check passes, 1 when one fails, 2 when it could not run.
set -u
export LC_ALL=C
B=${1:-}; MK=${2:-}; TREE=${3:-}
SERIAL=packages/sysutils/hades-update-channel/scripts/release-serial.sh
[ -d "$B/toolchain/bin" ] && [ -f "$MK" ] && [ -f "$TREE/projects/Generic/config/ovf.template" ] && [ -f "$TREE/$SERIAL" ] ||
  { echo "usage: $0 <build folder> <mkimage> <tree with projects/Generic/config/ovf.template and $SERIAL>"; exit 2; }
TPATH=$B/toolchain/bin:$B/toolchain/sbin:/usr/bin:/bin:/usr/sbin:/sbin
for t in parted mformat mcopy mmd mtype syslinux.mtools populatefs mke2fs tune2fs e2fsck fsck.fat qemu-img pigz; do
  PATH=$TPATH command -v $t > /dev/null || { echo "no $t in the build folder or the host"; exit 2; }
done
for f in share/syslinux/gptmbr.bin share/grub/bootx64.efi share/grub/bootia32.efi share/hades-secureboot/shimx64.efi; do
  [ -f "$B/toolchain/$f" ] || { echo "no $B/toolchain/$f"; exit 2; }
done
W=$(mktemp -d); trap 'rm -rf -- "$W"' EXIT
PASS=0 FAILS=0
check() { if [ "$2" = 0 ]; then echo "  ok   $1"; PASS=$((PASS + 1)); else echo "  FAIL $1"; FAILS=$((FAILS + 1)); fi; }

NAME=LibreELEC-Generic.x86_64-test
# (a serial number with letters, as scripts/image makes them: mformat takes it in hex, and blkid prints it in capitals)
UUID_SYS=AB12-CD34
UUID_STO=0f1e2d3c-4b5a-4968-8778-695a4b3c2d1e
# the stand-ins: a kernel and a system of random bytes, as the release folder of scripts/image has them
R=$W/release
mkdir -p "$R/target" "$R/licenses"
head -c 262144 /dev/urandom > "$R/target/KERNEL"
head -c 1048576 /dev/urandom > "$R/target/SYSTEM"
( cd "$R" && md5sum -t target/SYSTEM > target/SYSTEM.md5 && md5sum -t target/KERNEL > target/KERNEL.md5 )
echo "a licence" > "$R/licenses/test.txt"
echo "the notice" > "$R/NOTICE.md"
echo "the switch" > "$R/DIAG-OFF.TXT"
mkdir -p "$W/${SERIAL%/*}" && cp "$TREE/$SERIAL" "$W/$SERIAL"  # (ROOT is $W)

# mkimage of the project Generic into <target folder>, with the tools of <PATH>; its output into <log>; its version, 3.0
run() { # <target folder> <PATH> <log> [<version>]
  mkdir -p "$1"
  cp "$R/target/KERNEL" "$1/$NAME.kernel"; cp "$R/target/SYSTEM" "$1/$NAME.system"
  env -i PATH="$2" HOME="$W" ROOT="$W" SCRIPTS="$W" TOOLCHAIN="$B/toolchain" PROJECT_DIR="$TREE/projects" \
    PROJECT=Generic DEVICE=Generic DISTRO=LibreELEC DISTRO_HOME_URL=https://example.invalid TARGET_IMG="$1" \
    BUILD_NAME=$NAME IMAGE_NAME=$NAME BOOTLOADER=syslinux KERNEL_NAME=KERNEL TARGET_KERNEL_ARCH=x86 RELEASE_DIR="$R" \
    UUID_SYSTEM=$UUID_SYS UUID_STORAGE=$UUID_STO DISTRO_BOOTLABEL=LIBREELEC DISTRO_DISKLABEL=STORAGE UBOOT_SYSTEM= \
    EXTRA_CMDLINE= BUILDER_VERSION="${4-3.0}" SYSTEM_SIZE=64 SYSTEM_PART_START=8192 STORAGE_SIZE=32 OVA_SIZE=4096 SOURCE_DATE_EPOCH=1765843200 \
    /usr/bin/timeout 300 bash "$MK" > "$3" 2>&1
}
# what a run makes under the name of the image
OUTS="$NAME.img $NAME.img.gz $NAME.img.gz.sha256 $NAME.tmp $NAME.vmdk $NAME.ovf $NAME.ova $NAME.ova.sha256"
made() { local o l=""; for o in $OUTS; do [ -e "$1/$o" ] && l="$l $o"; done; echo "${l# }"; }

echo "1. a run that goes well"
G=$W/good
run "$G" "$TPATH" "$W/good.log"; rc=$?
check "1a exit status 0 (it was $rc)" $([ $rc = 0 ]; echo $?)
( cd "$G" && sha256sum -c --quiet "$NAME.img.gz.sha256" && sha256sum -c --quiet "$NAME.ova.sha256" ) > /dev/null 2>&1
check "1b the image and the appliance, each with its checksum" $?
gzip -t "$G/$NAME.img.gz" 2> /dev/null; check "1c the archive whole (gzip -t)" $?
gzip -dc "$G/$NAME.img.gz" > "$W/img" 2> /dev/null
T=$(PATH=$TPATH parted -s -m "$W/img" unit s print 2> /dev/null)
echo "$T" | grep -q '^1:8192s:139263s:[^:]*:[^:]*:system:[^;]*legacy_boot[^;]*;$' &&
  echo "$T" | grep -q '^2:139264s:204799s:[^:]*:[^:]*:storage:[^;]*;$' && [ "$(echo "$T" | grep -c '^[0-9]*:')" = 2 ]
check "1d its partition table: the system from sector 8192 (bootable) and the storage after it, nothing more" $?
o=$((8192 * 512))
PATH=$TPATH mtype -i "$W/img@@$o" ::/KERNEL 2> /dev/null | cmp -s - "$R/target/KERNEL" &&
  PATH=$TPATH mtype -i "$W/img@@$o" ::/SYSTEM 2> /dev/null | cmp -s - "$R/target/SYSTEM" &&
  PATH=$TPATH mtype -i "$W/img@@$o" ::/syslinux.cfg 2> /dev/null | grep -q "boot=UUID=$UUID_SYS disk=UUID=$UUID_STO" &&
  PATH=$TPATH mtype -i "$W/img@@$o" ::/EFI/BOOT/grub.cfg 2> /dev/null | grep -q "search --no-floppy --fs-uuid --set=root --hint=\"\${root}\" $UUID_SYS" &&
  PATH=$TPATH minfo -i "$W/img@@$o" :: 2> /dev/null | grep -q "serial number: ${UUID_SYS/-/}$"
check "1e its boot partition: the kernel, the system, both menus, and the serial number that they name" $?
dd if="$W/img" of="$W/part2" bs=512 skip=139264 count=65536 status=none 2> /dev/null
PATH=$TPATH debugfs -R 'ls -l /' "$W/part2" 2> /dev/null | grep -q '\.please_resize_me' &&
  [ "$(PATH=$TPATH debugfs -R 'cat /.hades-secureboot/key' "$W/part2" 2> /dev/null | wc -c)" = 4096 ]
check "1f its storage: the mark of the first start and the key slot of 4096 bytes" $?
PATH=$TPATH debugfs -R 'cat /.hades-setup/answers' "$W/part2" 2> /dev/null > "$W/answers"
[ "$(wc -c < "$W/answers")" = 4096 ] && [ "$(tr -s '\n' < "$W/answers")" = "hades-setup-slot 1" ] &&
  [ "$(PATH=$TPATH debugfs -R 'stat /.hades-setup/answers' "$W/part2" 2> /dev/null | grep -c 'Mode:  0600')" = 1 ] &&
  [ "$(PATH=$TPATH debugfs -R 'stat /.hades-setup' "$W/part2" 2> /dev/null | grep -c 'Mode:  0700')" = 1 ]
check "1j the file of what is answered in the installer: empty, 4096 bytes, its folder and it root's only" $?
[ "$(tar -tf "$G/$NAME.ova" 2> /dev/null | sort | tr '\n' ' ')" = "$NAME.ovf $NAME.vmdk " ] && [ "$(made "$G")" = "$NAME.img.gz $NAME.img.gz.sha256 $NAME.ova $NAME.ova.sha256" ]
st=$? m=$(made "$G")
# (the status is taken before the message: a command substitution in it would set $? to its own)
check "1g the appliance with its two files, and nothing else made (made: $m)" $st
told=$(PATH=$TPATH mtype -i "$W/img@@$o" ::/VERSION.TXT 2> /dev/null | tr -d '\r' | tail -n +2)
[ "$told" = "$(head -c 4096 "$R/target/SYSTEM" | md5sum | cut -d' ' -f1) $(bash "$TREE/$SERIAL" 3.0) 3.0" ]
check "1h VERSION.TXT says the version of that system: $told" $?
run "$W/own" "$TPATH" "$W/own.log" "20261222"; rc=$?
gzip -dc "$W/own/$NAME.img.gz" > "$W/img" 2> /dev/null
[ $rc = 0 ] && PATH=$TPATH mdir -b -i "$W/img@@$o" :: 2> /dev/null | grep -q SYSTEM &&
  ! PATH=$TPATH mdir -b -i "$W/img@@$o" :: 2> /dev/null | grep -q VERSION
check "1i a build whose version is not one of LibreELEC Hades has no such file" $?
rm -rf "$W/img" "$W/part2" "$W/own"

# fails <n> <what> <tool> <shell code that runs before the tool, with \$real and its arguments> [stale]: a run with that
# tool in its place; it must end with an error and leave nothing made. With "stale", the target folder first holds
# what the run that went well made (an earlier run under the same names).
fails() {
  local n=$1 what=$2 tool=$3 code=$4 stale=${5:-} D=$W/f$1 real rc st m
  mkdir -p "$D/bin" "$D/target"
  real=$(PATH=$TPATH command -v "$tool")
  printf '#!/bin/bash\nreal=%s\n%s\nexec "$real" "$@"\n' "$real" "$code" > "$D/bin/$tool"
  chmod +x "$D/bin/$tool"
  [ -n "$stale" ] && for o in $(made "$G"); do cp "$G/$o" "$D/target/$o"; done
  run "$D/target" "$D/bin:$TPATH" "$D/run.log"; rc=$?
  [ $rc != 0 ] && [ -z "$(made "$D/target")" ]
  st=$? m=$(made "$D/target")
  check "$n $what: exit $rc, made: ${m:-nothing}" $st
}
echo "2. a run where a step fails: an error, and nothing made"
fails 2a "the boot flag of the first partition not set" parted 'case " $* " in *" set 1 "*) exit 1 ;; esac'
fails 2b "a partition table whose storage starts 1 MiB after where it is written" parted \
  'a=("$@"); for i in "${!a[@]}"; do [ "${a[$i]}" = storage ] && a[$((i + 2))]=$((a[$((i + 2))] + 2048)); done; set -- "${a[@]}"'
fails 2c "the key slot of a wrong size" stat 'case "$*" in *".hades-secureboot/key"*) echo 4095; exit 0 ;; esac'
fails 2d "the disk of the appliance not converted" qemu-img '[ "$1" = convert ] && exit 1'
fails 2e "the appliance not packed" tar 'case " $* " in *" -cf "*".ova "*) exit 1 ;; esac'
fails 2f "the image not compressed, over an earlier run" pigz '[ "$1" = --best ] && exit 1' stale
fails 2g "an archive cut short, over an earlier run" pigz \
  'if [ "$1" = --best ]; then "$real" "$@" || exit; truncate -s 65536 "${@: -1}.gz"; exit 0; fi' stale
fails 2h "no checksum of the image" sha256sum 'case "$*" in *".img.gz"*) exit 1 ;; esac' stale
fails 2i "the file of the answers of a wrong size" stat 'case "$*" in *".hades-setup/answers"*) echo 4095; exit 0 ;; esac'

echo "MKIMAGE: $PASS checks passed, $FAILS failed"
[ $FAILS = 0 ]
