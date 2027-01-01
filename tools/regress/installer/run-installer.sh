#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# run-installer.sh: the installer for Linux (tools/hades-installer-linux) of the tree at REGRESS_LE_REF, and the texts of
# the two installers.
#   texts    tools/hades-installer/texts.py check, with the installer for Linux named so that it cannot be left out: each
#            text of the two installers written whole in its call, the catalogs of the languages and the markers of every
#            translation, the TEXTS of the installer for Linux; and each mutant of texts-mutants/ (a text that is not
#            written whole, T(variable), in the file named in it) must fail it, with the number of problems written in it
#            text (T(variable)), and one that sends a person away ("not supported"), must fail too
#   cards    cards_check.py: what each installer knows of the graphics cards (CARDS; Card.Of of PcLook.cs) is the same for
#            every device number of every maker, and which of them send Dolby Vision, HDR and HDR10+ over HDMI; one number
#            of a range changed must fail it
#   host     its self-test (--selftest) with the Python of the host: Ed25519 (RFC 8032), the signed SHA256SUMS with the
#            vectors of the installer for Windows, the policy of the root keys and the list of releases, the update file
#            placed in the storage of a drive, the disks that may be written (a disk inside the PC: what this system
#            uses of it, its serial number, its confirmation, and what is written to it as the installer for Windows
#            writes it), the write itself into a file, only from the image file that was checked and only to the
#            drive that was confirmed (an update too), never to a disk of sectors of 4096 bytes, the download and a
#            policy of the channel published in part; forget and boot-next on a folder of EFI variables;
#            Secure Boot with the vectors of the installer for Windows and of sbsign 0.9.4 (the key, its certificate, the
#            Authenticode signature, the request to shim, the immutable EFI variables, the system partition and the key
#            slot of a write, read in passes; the check of an update) and the secret of the drive in the kernel's order
#            (the two hashes of the kernel's tests, the list of drives, the map, the ext4 of the storage); what is said
#            of a file, of an image that cannot start with Secure Boot, of a disk, by forget and boot-next, and of a
#            drive that cannot be opened to be written or whose writing fails (in use, refused by a protection of the
#            system, by the seal of LibreELEC Hades), never with a reason in English, in any language; what is answered in
#            Leave it ready, and a copy of the settings of a drive, with a password and without one, from an ext4 made here
#   image    the same self-test with the Python of the image (the system tree of REGRESS_LE_BUILD), in a namespace of
#            its own; NOT-RUN without REGRESS_LE_BUILD
#   outside  installer_test.py: OpenSSL both ways, its keys against those of the tree and of the installer for Windows,
#            the drawings of its window against those of that one, and Python 3.8 (its grammar, and no call of the standard library that is newer)
#   same     same_test.py: the commands of before (write, update, forget, boot-next, download, verify, list, keys and the
#            help) against the installer of 2.0.1 (REGRESS_INSTALLER_BEFORE, a commit), in English, Spanish and German: every
#            byte that they print, what they ask, what they give back, the files and the EFI variables that they leave and
#            the lines of their log; and each mutant of same-mutants/ (a word more, a question more, another number given
#            back) must fail it
#   mutants  each mutant of mutants/ (a check taken out of the installer) must fail the self-test, with the number of
#            failed checks written in it (sb-*: the signature as sbsign writes it, the order of the secret of the drive,
#            the form of MokNew, the immutable flag put back; inside-*: a check of a disk inside the PC, or of what is
#            written to it; forget-*, boot-*: the list of the drives of the PC, and the entry that it starts next;
#            open-*: why a drive cannot be opened to be written; reason-*: a reason in English put back into what is
#            said; image-*, update-by-name: the file that was checked; same-disk-*, update-again-*, mount-*,
#            sb-update-device: the drive that was confirmed; sector-*: a disk of sectors of 4096 bytes; policy-half*:
#            a policy published in part; chosen-*: what a person chose of the other systems, which a repair keeps;
#            answers-*: what is answered in Leave it ready, its limits, its place in the image and the log; copy-*: the
#            copy of the settings, its password, its reading back and what a stop leaves; films-*: the space for films;
#            move-*: Hades moved to another disk, its identifiers, its menus and what a stop leaves; overwrite-*: what it held
#            written over as it is taken off a drive; key-*: the code for one phone, its letters, its picture, the order in
#            which it is written, and the log; locked-*: a storage that a person encrypted, which is not empty, damaged nor of
#            somebody else, goes whole, and leaves no key behind as it is taken off a drive; icon-*: a drawing of the
#            bar at the side)
#   moved    the space for films and the move to another disk, checked with programs of others (moved_test.py: sgdisk,
#            e2fsprogs, and the exfatprogs of the system tree of REGRESS_LE_BUILD): the partition table, the file systems,
#            every file, the menus, and the first drive as it was, between USB and a disk inside the PC, with blocks of
#            1 KiB, with a storage that had grown, and with films in clusters of another size; NOT-RUN without
#            REGRESS_LE_BUILD
#   phonekey the code for one phone that the two installers leave in a drive whose TV shows nothing (phone_key_test.py): its
#            picture against what the encoder of Kodi gives, module by module (29 codes, versions 1 to 25); the same bytes in
#            the same order as the installer for Windows, and so the note that asks for the version before; and with programs of others, those of the build tree of
#            REGRESS_LE_BUILD: fsck.fat, every other file as it was, and hades_key_code() of the init with the busybox of the
#            image, which finds the same letters. NOT-RUN without REGRESS_LE_BUILD. The vectors of the two installers are
#            made by mk-key-vectors.sh
#   leftward the window of the installer for Linux in Arabic, Hebrew and Persian (rtl_test.py): 20,000 lines made up and every text of
#            the installer in those languages, ordered and joined as fribidi does it; letters that are not joined, and brackets that are not
#            turned, must fail it. NOT-RUN without libfribidi.so.0
#   raidinfo tools/hades-raid-info/hades-raid-info.py, which reads how the RAID of an AMD motherboard describes itself, on
#            disks that are files (raid_info_test.py): it opens them to read only and reads the three areas that it says; the
#            marks and numbers of a description come out, and no name, serial number or text of the disks; and it says which
#            disks LibreELEC Hades leaves alone; each of its 10 mutations must fail
#   beside   packages/tools/installer/scripts/hades-beside, which puts LibreELEC Hades in the free space of a disk that has
#            another system and takes it away again, on disks that are files and a firmware that is a folder
#            (beside_test.py): what is refused (Windows, RAID, a table that is not whole twice...), that nothing of the
#            other system changes, its entry the last of the boot order, the power cut at each write of each step, a medium
#            or a firmware that is full, Secure Boot; and that the disk and the firmware are as they were once it is removed;
#            each of its 21 mutations must fail
#   besideuml the installer of the image whole (its windows answered by a list) doing the same in User-Mode Linux, with the
#            programs of the system tree of REGRESS_LE_BUILD (beside_uml_test.py): installed and removed, the power cut
#            while it is copied and then finished, a damaged medium, a medium that starts with Secure Boot; each of its 6
#            mutations must fail. NOT-RUN without REGRESS_LE_BUILD, or without REGRESS_UML: the folder with the kernel
#            (linux-a: User-Mode Linux with HOSTFS, EFI_PARTITION, VFAT_FS and EXT4_FS)
# The installer writes nothing outside the folder of its self-test, and the tests no drive. In QEMU against an image
# (installer_qemu.sh, not a stage): it writes a USB drive that is then started, and updates it; and it refuses a drive
# of sectors of 4096 bytes, and a drive put in the place of the one that was confirmed. And (moved_qemu.py,
# not a stage) a drive with a space for films started for the first time and again, then moved to an NVMe disk and to a larger
# USB drive and started there. The vectors of the two installers for a move are written by mk-move-vectors.py.
# usage: run-installer.sh all | verdict [<log>] | <stage>...       (settings: lib/regress.sh)
# Writes only under $REGRESS_WORK/installer.
set -uo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/../lib/regress.sh"
rg_init installer
SCRIPT=tools/hades-installer-linux/LibreELEC-Hades-Installer.py

# the installer of the tree at REGRESS_LE_REF into <dest>/inst.py
take() {
  mkdir -p "$1"
  git -C "$REGRESS_LE_GIT" show "$REGRESS_LE_REF:$SCRIPT" > "$1/inst.py" || { echo "no $SCRIPT at $REGRESS_LE_REF"; return 1; }
}

# texts_check <tree>: texts.py check of the two installers of <tree>
texts_check() {
  $RG_PY "$1/tools/hades-installer/texts.py" check --linux "$1/$SCRIPT"
}

stage_texts() {
  local T=$RG_W/texts m n f v
  rg_fresh "$T/tree"
  git -C "$REGRESS_LE_GIT" archive "$REGRESS_LE_REF" tools/hades-installer tools/hades-installer-linux | tar -x -C "$T/tree" ||
    { rg_item texts FAILED "no installers at $REGRESS_LE_REF"; return 1; }
  rg_log "$RG_W/logs/texts.log" texts_check "$T/tree"
  v=$(rg_pass "$RG_W/logs/texts.log" '^TEXTS OK$' '^PROBLEM')
  rg_item texts "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -m1 '^texts: ' "$RG_W/logs/texts.log" | cut -d';' -f1)"
  for m in "$HERE"/texts-mutants/*.py; do
    n=$(basename "$m" .py)
    f=$(sed -n 's/^# file: //p' "$m" | head -n 1)
    cp -a "$T/tree" "$T/$n"
    rg_edit "$T/$n/$f" "$m" > "$RG_W/logs/texts-mutant-$n.log" 2>&1 ||
      { rg_item "texts-mutant.$n" FAILED "the mutant does not apply: $(tail -n 1 "$RG_W/logs/texts-mutant-$n.log")"; continue; }
    rg_log "$RG_W/logs/texts-mutant-$n.log" texts_check "$T/$n"
    v=$(rg_fails "$RG_W/logs/texts-mutant-$n.log" "$(sed -n 's/^# fails: //p' "$m" | head -n 1)" '^PROBLEM')
    rg_item "texts-mutant.$n" "$(rg_say "$v")" "$(sed -n 's/^# //p' "$m" | head -n 1): $(rg_rest "$v"); $(grep -a -m1 '^PROBLEM' "$RG_W/logs/texts-mutant-$n.log" | cut -c1-120)"
  done
  rg_rm "$T"
}

stage_cards() {
  local T=$RG_W/cards v
  rg_le_tree "$T" $SCRIPT tools/hades-installer/PcLook.cs || { rg_item cards FAILED "no installers at $REGRESS_LE_REF"; return 1; }
  rg_log "$RG_W/logs/cards.log" $RG_PY "$HERE/cards_check.py" "$T/$SCRIPT" "$T/tools/hades-installer/PcLook.cs"
  v=$(rg_pass "$RG_W/logs/cards.log" '^ALL PASSED$' '^FAIL: ')
  rg_item cards "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -c '^PASS: ' "$RG_W/logs/cards.log") checks"
  sed 's/(0x1600, 0x163F)/(0x1600, 0x162F)/' "$T/$SCRIPT" > "$T/one.py"
  rg_log "$RG_W/logs/cards-mutant.log" $RG_PY "$HERE/cards_check.py" "$T/one.py" "$T/tools/hades-installer/PcLook.cs"
  v=$(rg_fails "$RG_W/logs/cards-mutant.log" 1 '^FAIL: ')
  rg_item cards-mutant.range "$(rg_say "$v")" "a range of one of them ends before: $(rg_rest "$v")"
  rg_rm "$T"
}

stage_host() {
  local T=$RG_W/host v
  rg_fresh "$T"
  take "$T" || { rg_item host FAILED "no installer"; return 1; }
  rg_log "$RG_W/logs/host.log" $RG_PY "$T/inst.py" --selftest "$T/st"
  v=$(rg_pass "$RG_W/logs/host.log" '^ALL PASSED$')
  rg_item host "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -c '^ok: ' "$RG_W/logs/host.log") checks, $(python3 -V)"
  rg_rm "$T"
}

# in_image <folder with run.sh>: run.sh by the shell of the image, inside its system tree (a user and mount namespace of
# its own, no privilege; the tree read only, the folder at /storage)
in_image() {
  local s=$REGRESS_LE_BUILD/image/system r rc
  [ -x "$s/usr/bin/python3" ] && [ -d "$s/storage" ] || { echo "no system tree with python3 in $s"; return 2; }
  r=$(mktemp -d)
  unshare --user --map-root-user --mount bash -c '
    set -e
    mount --rbind "$1" "$3"
    mount --rbind /dev "$3/dev"
    mount --rbind /proc "$3/proc"
    mount --bind "$2" "$3/storage"
    mount -o remount,bind,ro "$3"
    exec chroot "$3" /bin/sh /storage/run.sh
  ' bash "$s" "$1" "$r"
  rc=$?
  rmdir "$r" 2> /dev/null
  return $rc
}

stage_image() {
  local T=$RG_W/image v
  if [ -z "${REGRESS_LE_BUILD:-}" ]; then rg_item image NOT-RUN "REGRESS_LE_BUILD is not set"; return 0; fi
  rg_fresh "$T"
  take "$T" || { rg_item image FAILED "no installer"; return 1; }
  echo 'cd /storage && /usr/bin/python3 -I -B /storage/inst.py --selftest /storage/st' > "$T/run.sh"
  rg_log "$RG_W/logs/image.log" in_image "$T"
  v=$(rg_pass "$RG_W/logs/image.log" '^ALL PASSED$')
  rg_item image "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -o 'Python [0-9.]*' "$RG_W/logs/image.log" | tail -n 1) of the image"
  rg_rm "$T"
}

stage_outside() {
  local T=$RG_W/outside v
  rg_fresh "$T/keys"
  take "$T" || { rg_item outside FAILED "no installer"; return 1; }
  git -C "$REGRESS_LE_GIT" archive "$REGRESS_LE_REF" packages/sysutils/hades-update-channel/keys \
    packages/sysutils/hades-update-channel/roots tools/hades-installer/Signature.cs tools/hades-installer/Download.cs \
    tools/hades-installer/Parts.cs |
    tar -x -C "$T/keys" &&
    mv "$T/keys/packages/sysutils/hades-update-channel/keys" "$T/keys/packages/sysutils/hades-update-channel/roots" \
      "$T/keys/tools/hades-installer/Signature.cs" "$T/keys/tools/hades-installer/Download.cs" \
      "$T/keys/tools/hades-installer/Parts.cs" "$T/keys/" ||
    { rg_item outside FAILED "no keys of the update channel at $REGRESS_LE_REF"; return 1; }
  rg_log "$RG_W/logs/outside.log" $RG_PY "$HERE/installer_test.py" "$T/inst.py" "$T/work" "$T/keys"
  v=$(rg_pass "$RG_W/logs/outside.log" '^ALL PASSED$')
  rg_item outside "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -c '^ok: ' "$RG_W/logs/outside.log") checks, $(openssl version | cut -d' ' -f1-2)"
  rg_rm "$T"
}

stage_same() {
  local T=$RG_W/same m n v
  local before=${REGRESS_INSTALLER_BEFORE:-221ceeda886a}
  rg_fresh "$T"
  take "$T" && git -C "$REGRESS_LE_GIT" show "$before:$SCRIPT" > "$T/before.py" ||
    { rg_item same FAILED "no installer, or no commit $before"; return 1; }
  rg_log "$RG_W/logs/same.log" $RG_PY "$HERE/same_test.py" "$T/inst.py" "$T/before.py" "$T/work"
  v=$(rg_pass "$RG_W/logs/same.log" '^ALL PASSED$')
  rg_item same "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -c '^ok: ' "$RG_W/logs/same.log") scenes as in $before"
  for m in "$HERE"/same-mutants/*.py; do
    n=$(basename "$m" .py)
    mkdir -p "$T/$n"
    cp "$T/inst.py" "$T/$n/inst.py"
    rg_edit "$T/$n/inst.py" "$m" > "$RG_W/logs/same-mutant-$n.log" 2>&1 ||
      { rg_item "same-mutant.$n" FAILED "the mutant does not apply: $(tail -n 1 "$RG_W/logs/same-mutant-$n.log")"; continue; }
    rg_log "$RG_W/logs/same-mutant-$n.log" $RG_PY "$HERE/same_test.py" "$T/$n/inst.py" "$T/before.py" "$T/$n/work" en
    v=$(rg_fails "$RG_W/logs/same-mutant-$n.log" "$(sed -n 's/^# fails: //p' "$m" | head -n 1)" '^FAIL: ')
    rg_item "same-mutant.$n" "$(rg_say "$v")" "$(sed -n 's/^# //p' "$m" | head -n 1): $(rg_rest "$v"); $(grep -a -m1 '^FAIL: ' "$RG_W/logs/same-mutant-$n.log" | cut -c1-120)"
  done
  rg_rm "$T"
}

stage_mutants() {
  local T=$RG_W/mutants m n v own first
  rg_fresh "$T"
  take "$T" || { rg_item mutants FAILED "no installer"; return 1; }
  # (several at a time: each one has a folder of its own, and none of them measures how long anything takes)
  for m in "$HERE"/mutants/*.py; do
    n=$(basename "$m" .py)
    mkdir -p "$T/$n"
    cp "$T/inst.py" "$T/$n/inst.py"
    rg_edit "$T/$n/inst.py" "$m" > "$RG_W/logs/mutant-$n.log" 2>&1 || { touch "$T/$n/no"; continue; }
    while [ "$(jobs -rp | wc -l)" -ge "${REGRESS_JOBS:-6}" ]; do wait -n; done
    # (what one leaves, nearly 1 GB of drives that are files, goes at once: all of them together would be 150 GB)
    { rg_log "$RG_W/logs/mutant-$n.log" $RG_PY "$T/$n/inst.py" --selftest "$T/$n/st"; rg_rm "$T/$n/st"; } &
  done
  wait
  for m in "$HERE"/mutants/*.py; do
    n=$(basename "$m" .py)
    if [ -f "$T/$n/no" ]; then
      rg_item "mutant.$n" FAILED "the mutant does not apply: $(tail -n 1 "$RG_W/logs/mutant-$n.log")"; continue
    fi
    # (the number of failed checks that the mutant makes, measured when it was written: "# fails: <n>" in it; where one of
    # them depends on the moment at which a signal arrives, "-", and in "# own: <ERE>" the only ones that may fail, of which
    # the first one always does)
    own=$(sed -n 's/^# own: //p' "$m" | head -n 1)
    v=$(rg_fails "$RG_W/logs/mutant-$n.log" "$(sed -n 's/^# fails: //p' "$m" | head -n 1)" '^FAIL: ' "${own:+^FAIL: $own}")
    first=${own#(}; first=${first%%|*}
    if [ -n "$own" ] && ! grep -a -q "^FAIL: $first" "$RG_W/logs/mutant-$n.log"; then v="FAILED the check that it breaks did not fail: $first"; fi
    rg_item "mutant.$n" "$(rg_say "$v")" "$(sed -n 's/^# //p' "$m" | head -n 1): $(rg_rest "$v"); $(grep -a -m1 '^FAIL: ' "$RG_W/logs/mutant-$n.log" | cut -c1-120)"
  done
  rg_rm "$T"
}

stage_raidinfo() {
  local T=$RG_W/le-raidinfo S=tools/hades-raid-info/hades-raid-info.py L=$RG_W/logs/raid-info.log v
  rg_le_tree "$T" $S || { rg_item raid-info FAILED "no $S at $REGRESS_LE_REF"; return 1; }
  rg_log "$L" $RG_PY "$HERE/raid_info_test.py" "$T/$S" "$RG_W/raid-info"
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item raid-info "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
  mutations raid-info "$L" R 10
  rg_rm "$T"
}

# mutations <item> <log> <letter> <how many>: an item for each mutation of a test, by its line in the log
mutations() {
  local m
  for m in $(seq 1 "$4"); do
    if grep -a -q "^ok: mutation $3$m caught" "$2"; then rg_item "$1.mut.$3$m" PASSED "$(grep -a -m1 "^ok: mutation $3$m caught" "$2" | cut -c5-150)"
    else rg_item "$1.mut.$3$m" FAILED "$(grep -a -m1 "mutation $3$m " "$2" || echo 'no line of it')"; fi
  done
}

BESIDE=packages/tools/installer/scripts
SCREEN=projects/Generic/filesystem/usr/lib/libreelec/hades_screen.py

stage_beside() {
  local T=$RG_W/le-beside L=$RG_W/logs/beside.log v
  rg_le_tree "$T" $BESIDE $SCRIPT || { rg_item beside FAILED "no $BESIDE at $REGRESS_LE_REF"; return 1; }
  rg_log "$L" $RG_PY "$HERE/beside_test.py" "$T/$BESIDE/hades-beside" "$T/$SCRIPT" "$RG_W/beside"
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item beside "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' "$L") ok)"
  mutations beside "$L" B 36
  rg_rm "$T"
}

# the menus that scripts/mkimage of the tree $1 writes, into the folder $2 (as menus_of_mkimage of boot/run-boot.sh)
medium_menus() {
  rg_fresh "$2"
  awk '/^HIDE_INTERNAL_DISKS=/, /^BOOT_OPTIONS=/ { print }
       /^  cat <<EOF >"\$\{IMG_TMP\}\/(syslinux|grub)\.cfg"( \|\| die "[^"]*")?$/, /^EOF$/ { print }' "$1/scripts/mkimage" > "$2/menus.sh"
  [ "$(grep -c '^  cat <<EOF >' "$2/menus.sh")" = 2 ] || { echo "the boot entries are not where they were in scripts/mkimage"; return 1; }
  ( IMG_TMP=$2 UUID_SYSTEM=0A1B-2C3D UUID_STORAGE=0a1b2c3d-4e5f-4a6b-8c7d-9e0f1a2b3c4d KERNEL_NAME=KERNEL
    . "$2/menus.sh" ) < /dev/null
}

stage_besideuml() {
  local T=$RG_W/le-besideuml L=$RG_W/logs/besideuml.log v
  if [ -z "${REGRESS_LE_BUILD:-}" ] || [ ! -x "${REGRESS_UML:-}/linux-a" ]; then
    rg_item besideuml NOT-RUN "REGRESS_LE_BUILD, or REGRESS_UML with linux-a, is not set"; return 0
  fi
  rg_le_tree "$T" $BESIDE $SCRIPT $SCREEN scripts/mkimage && medium_menus "$T" "$T/menus" > "$RG_W/logs/besideuml-menus.log" 2>&1 ||
    { rg_item besideuml FAILED "no $BESIDE, or no menus, at $REGRESS_LE_REF"; return 1; }
  # (not alone, -I: it is made of two files)
  rg_log "$L" python3 -B "$HERE/beside_uml_test.py" "$T" "$REGRESS_LE_BUILD" "$REGRESS_UML" "$T/menus" "$RG_W/besideuml"
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item besideuml "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' "$L") ok)"
  mutations besideuml "$L" U 6
  rg_rm "$T"
}

# the space for films and the move to another disk, with programs of others (moved_test.py)
stage_moved() {
  local T=$RG_W/moved L=$RG_W/logs/moved.log v system=${REGRESS_LE_BUILD:-}/image/system
  [ -x "$system/usr/sbin/fsck.exfat" ] || { rg_item moved NOT-RUN "no fsck.exfat: REGRESS_LE_BUILD is not set, or has no system tree"; return 0; }
  rg_fresh "$T"
  take "$T" || { rg_item moved FAILED "no installer"; return 1; }
  rg_log "$L" python3 -I "$HERE/moved_test.py" "$T/inst.py" "$system" "$T/work"
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item moved "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' "$L") ok)"
  rg_rm "$T"
}

# the code for one phone, against the encoder of Kodi, fsck.fat and the init of the image (phone_key_test.py)
stage_phonekey() {
  local T=$RG_W/phonekey L=$RG_W/logs/phonekey.log v
  if [ -z "${REGRESS_LE_BUILD:-}" ]; then rg_item phonekey NOT-RUN "REGRESS_LE_BUILD is not set"; return 0; fi
  rg_le_tree "$T/le" $SCRIPT tools/hades-installer/KeyVectors.cs tools/hades-installer/BackTests.cs packages/sysutils/busybox/scripts/init ||
    { rg_item phonekey FAILED "no installers, or no init, at $REGRESS_LE_REF"; return 1; }
  mkdir -p "$T/le/tools/regress/installer" "$T/work"
  cp "$HERE/phone_key_test.py" "$T/le/tools/regress/installer/"
  rg_log "$L" $RG_PY "$T/le/tools/regress/installer/phone_key_test.py" "$T/work"
  v=$(rg_pass "$L" '^ALL PASSED$' '^FAIL: ')
  rg_item phonekey "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -a -c '^ok:' "$L") ok)"
  rg_rm "$T"
}

stage_leftward() {
  local T=$RG_W/leftward L=$RG_W/logs/leftward v m
  rg_fresh "$T"
  take "$T" || { rg_item leftward FAILED "no installer"; return 1; }
  rg_log "$L.log" env INSTALLER="$T/inst.py" $RG_PY "$HERE/rtl_test.py"
  if grep -a -q '^NOT-RUN' "$L.log"; then rg_item leftward NOT-RUN "$(grep -a -m1 '^NOT-RUN' "$L.log")"; return 0; fi
  v=$(rg_pass "$L.log" '^ALL PASSED$' '^FAIL: ')
  rg_item leftward "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -c '^ok: ' "$L.log") of 2"
  for m in "joined|s/'medial' if behind and ahead/'initial' if behind and ahead/|a letter between two others joins one side alone" \
           "turned|s/c.translate(MIRRORED) if x % 2/c.translate(MIRRORED) if x % 7 == 6/|the brackets are not turned"; do
    sed "$(cut -d'|' -f2 <<< "$m")" "$T/inst.py" > "$T/mutant.py"
    cmp -s "$T/inst.py" "$T/mutant.py" && { rg_item "leftward-mutant.${m%%|*}" FAILED "the mutant does not apply"; continue; }
    rg_log "$L-${m%%|*}.log" env INSTALLER="$T/mutant.py" $RG_PY "$HERE/rtl_test.py" 2000
    v=$(rg_fails "$L-${m%%|*}.log" 2 '^FAIL: ')
    rg_item "leftward-mutant.${m%%|*}" "$(rg_say "$v")" "${m##*|}: $(rg_rest "$v")"
  done
  rg_rm "$T"
}

rg_main "texts cards host image outside same mutants moved phonekey leftward raidinfo beside besideuml" "$@"
