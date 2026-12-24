#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Host test of what the installer of the image shows of a disk before it erases it whole ("Quick Install"): in its menu the
# serial number, and in its two questions the model, the connection, the size, the serial number and the partitions, as
# hades-beside says them (card, serials: beside_test.py checks those). The functions are the installer's own, up to the
# line where it starts to write, with the disks of a made up folder and with stubs of parted and whiptail. What it does has to be
# what the installer of before does: the same disks offered, the same one chosen, the same questions, and no other command.
# But for its list, which has the disks with a system at the end and opens on one with nothing on it, or on "Back".
# The screens that ask in its place (hades-installer-screen) are not there here: installer_screens_test.py looks at them.
#
# Usage: installer_disk_test.sh <busybox> <installer> <installer of before>
# Exit 0 when every check passes, 1 when one fails, 2 when the test could not run.
set -u
export LC_ALL=C
BB=${1:-}; NEW=${2:-}; OLD=${3:-}
[ -x "$BB" ] && [ -f "$NEW" ] && [ -f "$OLD" ] || { echo "usage: $0 <busybox> <installer> <installer of before>"; exit 2; }
T=$(mktemp -d)
trap 'rm -rf -- "$T"' EXIT
ok=0; bad=0
check() { if [ "$2" = "$3" ]; then ok=$((ok + 1)); echo "ok   $1"; else bad=$((bad + 1)); echo "FAIL $1"; echo "     got:  $2"; echo "     want: $3"; fi; }
has() { case "$2" in *"$3"*) check "$1" yes yes;; *) check "$1" "$2" "...$3...";; esac; }

mkdir -p "$T/bin" "$T/tmp"
for a in sh cat grep sed cut head tail tr echo printf rm; do ln -s "$BB" "$T/bin/$a"; done
for d in sda sdb nvme0n1; do mkdir -p "$T/sys/$d/queue"; echo 512 > "$T/sys/$d/queue/logical_block_size"; echo 0 > "$T/sys/$d/ro"; done
echo 3 > "$T/sys/sda/diskseq"; echo 4 > "$T/sys/sdb/diskseq"; echo 1 > "$T/sys/nvme0n1/diskseq"
for d in sda sdb nvme0n1; do echo 1000215216 > "$T/sys/$d/size"; done
echo 'tmpfs / tmpfs rw 0 0' > "$T/mounts"
cat > "$T/bin/parted" <<'S'
#!/bin/sh
echo "parted $*" >> "$HT/ran"
one() { echo "$1:512GB:scsi:512:512:gpt:$2:;"; }
case "$*" in
  "-s -m -l") one /dev/nvme0n1 "WD Blue SN580"; one /dev/sda "Portable SSD"; one /dev/sdb "Portable SSD";;
  *nvme0n1*) one /dev/nvme0n1 "WD Blue SN580";;
  *sda*) one /dev/sda "Portable SSD";;
  *sdb*) one /dev/sdb "Portable SSD";;
esac
S
cat > "$T/bin/whiptail" <<'S'
#!/bin/sh
for a in "$@"; do printf '[%s]\n' "$a"; done >> "$HT/shown"
echo ---- >> "$HT/shown"
case "$*" in
  *--menu*) echo "whiptail menu" >> "$HT/ran"; echo -n "$HT_CHOICE" >&2;;
  *--yesno*) echo "whiptail yesno" >> "$HT/ran"; [ -z "$HT_NO" ];;
  *) echo "whiptail other" >> "$HT/ran";;
esac
S
cat > "$T/bin/beside" <<'S'
#!/bin/sh
[ -z "$HT_BROKEN" ] || { echo "broken" >&2; exit 1; }
case "$1" in
  serials) echo "/dev/nvme0n1|NV0001"; echo "/dev/sda|USB-A"; echo "/dev/sdb|USB-B"
    [ -z "$2" ] || printf '/dev/nvme0n1|system|Windows\n/dev/sda|%s|\n/dev/sdb|empty|\n' "${HT_SDA:-data}" > "$2.kinds";;
  card) printf '%s\n' "Portable \\nSSD ($2)" "USB" "512.1 GB" "Serial number: OF$2" "" "Everything on it is erased:" "Partition 1: 512.1 GB, Films";;
esac
S
chmod +x "$T/bin/parted" "$T/bin/whiptail" "$T/bin/beside"

part() { # the functions of an installer, up to where it writes
  sed -n -e '/^get_device_unmount() {/,/^}/p' -e '/^create_device_list() {/,/^}/p' -e '/^hades_disk_id() {/,/^}/p' \
      -e '/^hades_order() {/,/^}/p' -e '/^hades_q_disks() {/,/^}/p' -e '/^hades_disk_held() {/,/^}/p' -e '/^hades_disk_read_only() {/,/^}/p' -e '/^hades_disk_chosen() {/,/^}/p' "$1"
  # (what asks, since there are screens)
  sed -n -e '/^HADES_SCREEN=/p' -e '/^hades_q() {/,/^}/p' -e '/^hades_q_unready() {/,/^}/p' -e '/^hades_ask() {/,/^}/p' \
      -e '/^hades_text() {/,/^}/p' -e '/^hades_begin() {/,/^}/p' "$1"
  sed -n '/^do_install_quick() {/,/# start the progress bar/p' "$1"
  echo '  echo "it writes to $INSTALL_DEVICE ($PART1 $PART2 $HADES_DISKSEQ)" >> $HT/ran'
  echo '}'
}
run() { # installer, disk chosen
  { echo "BACKTITLE=B DIALOG_OPTIONS= HADES_TAB=\"$(printf '\t')\" TMPDIR=$T/tmp LOGFILE=$T/log BESIDE=$T/bin/beside"
    echo 'msg_no_device() { echo "no disk" >> $HT/ran; }; prompt_gpt() { :; }; prompt_backup_unpack() { :; }; hades_prepare_boot() { :; }'
    part "$1" | sed -e "s#/sys/block#$T/sys#g" -e "s#/proc/mounts#$T/mounts#g"
    echo do_install_quick; } > "$T/run.sh"
  rm -f "$T/ran" "$T/shown"
  env -i PATH="$T/bin" HT="$T" HT_CHOICE="$2" HT_BROKEN="${BROKEN:-}" HT_NO="${NO:-}" HT_SDA="${SDA:-}" "$T/bin/sh" "$T/run.sh" > "$T/out" 2>&1
  [ -s "$T/out" ] && { echo "     it said: $(head -3 "$T/out")"; }
  cat "$T/ran"
}
grep -q '# start the progress bar' "$NEW" && grep -q '# start the progress bar' "$OLD" || { echo "the installer has no such line"; exit 2; }

# (what it reads of each disk is read in the order of the list)
in_order() { { grep '^parted .* print$' | sort; } < "$T/ran"; grep -v '^parted .* print$' "$T/ran"; }
for d in /dev/sdb /dev/nvme0n1; do
  before=$(run "$OLD" $d > /dev/null; in_order)
  now=$(run "$NEW" $d > /dev/null; in_order)
  has "it installs on the disk chosen, $d" "$before" "it writes to $d"
  check "... and does what it did before, in the same order" "$now" "$before"
done
menu=$(sed '/^\[--default-item\]$/,+1d' "$T/shown" | grep -A 1 '^\[/dev/' | head -8 | grep -v '^--$' | tr '\n' ' ')
check "the menu says the serial number of each disk, with the empty one first and the one with a system at the end" "$menu" \
  "[/dev/sdb] [Portable_SSD_512GB,_serial_USB-B] [/dev/sda] [Portable_SSD_512GB,_serial_USB-A] [/dev/nvme0n1] [WD_Blue_SN580_512GB,_serial_NV0001] "
opens() { grep -A 1 '^\[--default-item\]' "$T/shown" | sed -n 2p; }
check "it opens on the empty disk" "$(opens)" "[/dev/sdb]"
has "and says what the others have" "$(cat "$T/shown")" 'Without partitions: /dev/sdb\nWith data: /dev/sda\nWith a system: /dev/nvme0n1 (Windows)\n\nPlease select a device:'
SDA=empty run "$NEW" /dev/sdb > /dev/null
check "of two empty ones, on the one that the system lists first" "$(opens)" "[/dev/sda]"
for no in Back no ""; do
  check "to choose \"${no:-nothing}\" goes back, and nothing more is asked" "$(run "$NEW" "$no" | tail -1)" "whiptail menu"
done
run "$NEW" /dev/sdb > /dev/null
check "both questions have what the disk is, and what is on it" "$(grep -c 'Serial number: OF/dev/sdb' "$T/shown") $(grep -c 'Partition 1: 512.1 GB, Films' "$T/shown")" "2 2"
has "... and say that it is wiped out" "$(cat "$T/shown")" 'the target disk will be wiped out:\n\nPortable /nSSD (/dev/sdb)'
check "to say no writes nothing" "$(NO=1 run "$NEW" /dev/sdb | tail -1)" "whiptail yesno"
# (its window is as it was, but that it opens on "Back", and says that nothing is known of the disks)
before=$(BROKEN=1 run "$OLD" /dev/sda; cat "$T/shown")
now=$(BROKEN=1 run "$NEW" /dev/sda; sed -e 's/^\[77\]$/[50]/' -e '/^\[--default-item\]$/,+1d' -e '/^\[Back\]$/{N;/\n\[To the menu\]$/d}' -e 's/^\[23\]$/[20]/' -e 's/^\[6\]$/[5]/' \
  -e 's/With data: .*\\n\\n\(Please\)/\1/' "$T/shown")
check "where the disk cannot be read, it shows what it showed before" "$now" "$before"
check "... and opens on \"Back\"" "$(opens)" "[Back]"
has "... and says that nothing is known of them" "$(cat "$T/shown")" 'With data: /dev/nvme0n1 (it is not known what it holds), /dev/sda (it is not known what it holds), /dev/sdb (it'
echo "$ok passed, $bad failed"
[ $bad = 0 ]
