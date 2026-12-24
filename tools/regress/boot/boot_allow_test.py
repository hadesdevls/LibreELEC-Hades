#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Another system of the PC allowed at the computer, once (the init of the initramfs: hades_boot_request and what it
takes part in).

"Restart into another system" of Kodi leaves a request for one that nobody allowed yet, and the next start asks a person
before the seal. Here the functions of the init are run by the busybox of the initramfs, from hades_seal_prepare to
do_reboot, and hades-bootnext by the busybox of the image, as in a start, on the variables of a firmware made for the
test and folders for the boot partition and the storage; the rest of the start is stand-ins. Each case is one start:
what a person was asked, what is kept on the boot partition, what the settings are told, which entries go to the seal
(bootnext=), whether the computer restarts, and every variable of the firmware byte by byte. The boot partition can only
be written while the init has it writable. What is allowed is the decision hades-boot-allowed, in two copies
(hades-verity of the tree, built for this machine; with Secure Boot it has to be signed with the key of the computer,
which system_start_test.py has); before 3.0 it was one plain file.

usage: boot_allow_test.py <busybox of the initramfs> <busybox of the image> <init> <hades-bootnext> <hades-verity>
                          <work folder>
"""
import hashlib
import os
import re
import shutil
import struct
import subprocess
import sys
import uuid
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

INITRAMFS, IMAGE = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
INIT, BOOTNEXT, VERITY, WORK = Path(sys.argv[3]), Path(sys.argv[4]), Path(sys.argv[5]).resolve(), Path(sys.argv[6]).resolve()
GLOBAL = "8be4df61-93ca-11d2-aa0d-00e098032b8c"
FUNCTIONS = ("keep_this_start do_reboot hades_request_result hades_confirm_flash hades_decision "
             "hades_flash_open hades_decision_keep hades_decision_lines hades_decision_drop hades_protection hades_protection_set "
             "hades_protection_keep hades_off hades_protection_renew hades_protection_say hades_unsealed_always "
             "hades_unsealed_renew hades_bootnext hades_boot_kept "
             "hades_boot_keep hades_boot_entries hades_boot_request hades_boot_forget hades_request_file hades_requests "
             "hades_seal_prepare").split()
VARIABLES = ("HADES_REQ HADES_EFIVARS HADES_UNSEALED_TEXT HADES_UNSEALED_IS HADES_UNSEALED_OLD HADES_BOOT_ALLOWED "
             "HADES_BOOT_CHOSEN HADES_PROTECTION_READ HADES_PROTECTION_OLD HADES_LEVEL HADES_NOTICES HADES_ASK "
             "HADES_ASK_NEW HADES_STORE HADES_CLEAN").split()

ESP = {name: str(uuid.UUID(int=0xa1b2c3d4e5f64789abcdef0123456000 + i))
       for i, name in enumerate(("hades", "windows", "steam", "linux"))}


def numbers(*words):
    return struct.pack("<I%dH" % len(words), 7, *words)


def option(name, part, file):
    """a boot entry, as efivarfs shows it (EFI_LOAD_OPTION after 4 bytes of attributes)"""
    disk = struct.pack("<BBHIQQ", 4, 1, 42, 1, 2048, 1048576) + uuid.UUID(ESP[part]).bytes_le + b"\2\2"
    path = (file + "\0").encode("utf-16-le")
    way = disk + struct.pack("<BBH", 4, 4, 4 + len(path)) + path + b"\x7f\xff\4\0"
    return struct.pack("<IIH", 7, 1, len(way)) + (name + "\0").encode("utf-16-le") + way


def sum_of(blob):
    return hashlib.sha256(blob).hexdigest()


WINDOWS = option("Windows Boot Manager", "windows", r"\EFI\Microsoft\Boot\bootmgfw.efi")
STEAM = option("SteamOS", "steam", r"\EFI\steamos\steamcl.efi")
STEAM_NEW = option("SteamOS", "steam", r"\EFI\steamos\new.efi")
FEDORA = option("Fedora", "linux", r"\EFI\fedora\shimx64.efi")
HADES = option("UEFI: HIKSEMI, Partition 1", "hades", r"\EFI\BOOT\BOOTX64.EFI")
SAME_DISK = option("Hades", "hades", r"\EFI\hades\grub.efi")
# (what a shell would run, if the name ever got into a command)
NASTY = option("It's $(touch pwned) `touch pwned`\"; x", "linux", r"\EFI\x\x.efi")
NASTY_NAME = "It's $(touch pwned) `touch pwned`\"; x"
MANY = {n: option("Linux %d" % n, "linux", r"\EFI\linux%d\grubx64.efi" % n) for n in range(0x10, 0x19)}
BASE = {0: WINDOWS, 1: STEAM, 2: FEDORA, 3: HADES}


def allow(n, blob):
    return "allow %04X %s\n" % (n, sum_of(blob))


def kept(*systems):
    return "".join("%s %s\n" % (sum_of(blob), name) for blob, name in systems)


STEAM_KEPT, FEDORA_KEPT = kept((STEAM, "SteamOS")), kept((FEDORA, "Fedora"))
NOT_ALLOWED = "boot: not allowed (nobody allowed it at the computer)"
NOT_A_REQUEST = "boot: not a request (taken as nothing)"
GONE = "boot: failed (the firmware no longer has the entry 0001 as it was)"
LEAVE = "same"


class Case:
    """one start: the firmware, the requests and what is allowed before it, the answer of the person; and after it what
    was asked, what the seal gets (None: the computer restarted instead), what is allowed, the results and BootNext"""

    def __init__(self, name, requests=None, before="", yes=False, options=BASE, order=None, asked=(), seal="0003,0000",
                 allowed=None, results=(), next_=None, left=(), log=None, flash_fails=False, frozen=False, uefi=True,
                 menus="same", link=False, old=False, sb=False):
        self.name, self.requests, self.before, self.yes, self.options = name, requests or {}, before, yes, options
        self.order = sorted(options) if order is None else order
        self.asked, self.seal, self.results, self.next, self.left = list(asked), seal, list(results), next_, set(left)
        self.allowed = before if allowed is None else allowed
        self.log, self.flash_fails, self.frozen, self.uefi, self.menus = log, flash_fails, frozen, uefi, menus
        self.link, self.old, self.sb = link, old, sb


CASES = [
    Case("nothing asked for, nothing allowed"),
    Case("asked for, a yes: kept, and the computer restarts into it", {"boot": allow(1, STEAM)}, yes=True,
         asked=["boot SteamOS"], allowed=STEAM_KEPT, seal=None, next_=1),
    Case("asked for, a no: nothing changes, and the settings say so", {"boot": allow(1, STEAM)}, asked=["boot SteamOS"],
         results=[NOT_ALLOWED]),
    Case("a start after it was allowed: the seal names it, nothing asked", before=STEAM_KEPT, seal="0003,0000,0001"),
    Case("two allowed", before=FEDORA_KEPT + STEAM_KEPT, seal="0003,0000,0001,0002"),
    Case("no Windows", before=STEAM_KEPT, options={1: STEAM, 3: HADES}, seal="0003,0001"),
    Case("the entry changed since: not to the seal", before=STEAM_KEPT, options={**BASE, 1: STEAM_NEW}),
    Case("the entry has another number: that one", before=STEAM_KEPT, options={0: WINDOWS, 1: FEDORA, 3: HADES, 7: STEAM},
         seal="0003,0000,0007"),
    Case("the entry is gone", before=STEAM_KEPT, options={0: WINDOWS, 3: HADES}),
    Case("allowed, but on the partition of this system", before=kept((SAME_DISK, "Hades")),
         options={**BASE, 5: SAME_DISK}),
    Case("asked for, allowed already: not asked again", {"boot": allow(1, STEAM)}, before=STEAM_KEPT, seal=None, next_=1),
    Case("asked for, the entry changed since: not asked", {"boot": allow(1, STEAM)}, yes=True,
         options={**BASE, 1: STEAM_NEW}, results=[GONE]),
    Case("asked for, Windows named: not asked", {"boot": allow(0, WINDOWS)}, yes=True,
         results=["boot: failed (the firmware no longer has the entry 0000 as it was)"]),
    Case("asked for, the partition of this system: not asked", {"boot": allow(5, SAME_DISK)}, yes=True,
         options={**BASE, 5: SAME_DISK}, results=["boot: failed (the firmware no longer has the entry 0005 as it was)"]),
    Case("asked for again after it changed: the new one in place of the old one", {"boot": allow(1, STEAM_NEW)},
         before=STEAM_KEPT + FEDORA_KEPT, yes=True, options={**BASE, 1: STEAM_NEW}, asked=["boot SteamOS"],
         allowed=FEDORA_KEPT + kept((STEAM_NEW, "SteamOS")), seal=None, next_=1),
    Case("a name that a shell would run", {"boot": allow(5, NASTY)}, yes=True, options={**BASE, 5: NASTY},
         asked=["boot " + NASTY_NAME], allowed=kept((NASTY, NASTY_NAME)), seal=None, next_=5),
    Case("a ninth system: the first one goes", {"boot": allow(0x18, MANY[0x18])}, yes=True, options={**BASE, **MANY},
         before=kept(*((MANY[n], "Linux %d" % n) for n in range(0x10, 0x18))), asked=["boot Linux 24"],
         allowed=kept(*((MANY[n], "Linux %d" % n) for n in range(0x11, 0x19))), seal=None, next_=0x18),
    Case("as many as the seal takes", options={**BASE, **MANY},
         before=kept(*((MANY[n], "Linux %d" % n) for n in range(0x10, 0x19))),
         seal="0003,0000,0011,0012,0013,0014,0015,0016,0017,0018"),
    Case("a yes, the boot partition cannot be written: this once", {"boot": allow(1, STEAM)}, yes=True, flash_fails=True,
         asked=["boot SteamOS"], allowed="", seal=None, next_=1,
         log="hades-seal: SteamOS was allowed at the computer, which could not be kept on the boot partition: it is asked "
             "again"),
    Case("a yes, the firmware does not take it: the start goes on", {"boot": allow(1, STEAM)}, yes=True, frozen=True,
         asked=["boot SteamOS"], allowed=STEAM_KEPT, seal="0003,0000,0001",
         results=["boot: failed (BootNext could not be set to 0001: error=not-written)"]),
    Case("a start without the variables of the firmware", {"boot": allow(1, STEAM)}, before=STEAM_KEPT, yes=True,
         uefi=False, seal="", results=[GONE]),
    *(Case("not a request: " + what, {"boot": text}, yes=True, results=[NOT_A_REQUEST]) for what, text in (
        ("nothing in it", ""), ("no sum", "allow 0001\n"), ("a short number", "allow 1 %s\n" % sum_of(STEAM)),
        ("a word more", allow(1, STEAM).strip() + " x\n"), ("a sum in capitals", "allow 0001 %s\n" % sum_of(STEAM).upper()),
        ("another word", "start 0001 %s\n" % sum_of(STEAM)),
        ("a command", "allow 0001 $(touch pwned)\n"), ("on its second line", "\n" + allow(1, STEAM)))),
    Case("a link in the place of the request", {"boot": allow(1, STEAM)}, yes=True, link=True, results=[NOT_A_REQUEST]),
    # what takes the permission away
    Case("one taken away", {"noboot": sum_of(STEAM) + "\n"}, before=STEAM_KEPT + FEDORA_KEPT, allowed=FEDORA_KEPT,
         seal="0003,0000,0002", results=["noboot: done"]),
    Case("the last one taken away: no file is left", {"noboot": sum_of(STEAM) + "\n"}, before=STEAM_KEPT, allowed="",
         results=["noboot: done"]),
    Case("two taken away", {"noboot": sum_of(STEAM) + "\n" + sum_of(FEDORA) + "\n"}, before=STEAM_KEPT + FEDORA_KEPT,
         allowed="", results=["noboot: done"]),
    Case("taken away, not a request", {"noboot": "all\n"}, before=STEAM_KEPT, seal="0003,0000,0001",
         results=["noboot: not a request (taken as nothing)"]),
    Case("taken away, the boot partition cannot be written", {"noboot": sum_of(STEAM) + "\n"}, before=STEAM_KEPT,
         flash_fails=True, seal="0003,0000,0001", results=["noboot: failed (the boot partition could not be written)"]),
    Case("taken away and asked for again: asked", {"noboot": sum_of(STEAM) + "\n", "boot": allow(1, STEAM)},
         before=STEAM_KEPT, asked=["boot SteamOS"], allowed="", results=["noboot: done", NOT_ALLOWED]),
    # the other requests, and what else a start does
    Case("a yes: the other requests wait for the next start of this system",
         {"boot": allow(1, STEAM), "unseal": "once\n", "seal": "always\n"}, yes=True, asked=["boot SteamOS"],
         allowed=STEAM_KEPT, seal=None, next_=1, left=("unseal", "seal")),
    Case("a no: the other requests are made", {"boot": allow(1, STEAM), "unseal": "once\n"},
         asked=["boot SteamOS", "once"], results=[NOT_ALLOWED, "unseal once: not allowed (nobody allowed it at the computer)"]),
    Case("what a release before 3.0 kept", before=STEAM_KEPT, old=True, seal="0003,0000,0001"),
    Case("what a release before 3.0 kept, with Secure Boot: not to the seal", before=STEAM_KEPT, old=True, sb=True),
    Case("the same, asked for: asked again", {"boot": allow(1, STEAM)}, before=STEAM_KEPT, old=True, sb=True,
         asked=["boot SteamOS"], results=[NOT_ALLOWED]),
    Case("a yes with Secure Boot, and no key to sign it with: this once", {"boot": allow(1, STEAM)}, yes=True, sb=True,
         asked=["boot SteamOS"], allowed="", seal=None, next_=1,
         log="hades-seal: hades-boot-allowed on the boot partition: this computer has no key to sign it with"),
    Case("the file of the boot partition damaged: only whole lines count", old=True,
         before=STEAM_KEPT + "\n" + sum_of(FEDORA) + "\n" + sum_of(FEDORA)[:40] + " Fedora\nx " + FEDORA_KEPT,
         seal="0003,0000,0001"),
    Case("a restart for the menus comes back to this system", before=STEAM_KEPT, menus="changed", seal=None, next_=3),
]

# (each must make the cases named fail; None: any)
MUTATIONS = [
    ("A1", "nobody is asked", '    if ! hades_confirm boot "$name"; then', "    if false; then", None),
    ("A2", "the restart of the init puts this system in place of the choice",
     '  [ -z "$HADES_BOOT_CHOSEN" ] || return 0\n  [ -d "$v" ]', '  [ -d "$v" ]',
     {c.name for c in CASES if c.next not in (None, 3)}),
    ("A3", "an entry that changed goes to the seal", "      if (f[2] in kept) out", "      if (1) out", None),
    ("A4", "the name of an entry in a command", '    echo "$1" | hades_decision_keep $HADES_BOOT_ALLOWED',
     '    eval "echo \\"$1\\"" | hades_decision_keep $HADES_BOOT_ALLOWED', None),
    ("A5", "more than the seal takes", "hades_decision_lines $HADES_BOOT_ALLOWED | sed -n '/^[0-9a-f]\\{64\\} ./p' | tail -n 8",
     "hades_decision_lines $HADES_BOOT_ALLOWED | sed -n '/^[0-9a-f]\\{64\\} ./p'", {"as many as the seal takes"}),
    ("A6", "a link is read", '  hades_request_file "$d/boot" && req=', "  req=", {"a link in the place of the request"}),
    ("A7", "the variables are left writable", "        mount -o remount,ro $v\n", "", None),
    ("A8", "the record of before is not taken away", '[ "$x" = "$name" ] && ! echo', "false && ! echo",
     {"asked for again after it changed: the new one in place of the old one"}),
    ("A9", "an entry allowed already is asked again", '  if ! hades_boot_kept | grep -q "^$sum "; then', "  if true; then",
     {"asked for, allowed already: not asked again"}),
    ("A10", "the other requests are made before a restart into another system",
     '    hades_boot_request\n    [ -z "$HADES_BOOT_CHOSEN" ] || return 0\n', "    hades_boot_request\n",
     {"a yes: the other requests wait for the next start of this system"}),
    ("A11", "what the person allowed is not given to the seal", '    [ -n "$others" ] && list=', "    false && list=", None),
    ("A12", "the words of the request are not looked at",
     "  n=$(echo \"$req\" | sed -n 's/^allow \\([0-9A-F]\\{4\\}\\) [0-9a-f]\\{64\\}$/\\1/p')\n"
     "  sum=$(echo \"$req\" | sed -n 's/^allow [0-9A-F]\\{4\\} \\([0-9a-f]\\{64\\}\\)$/\\1/p')\n",
     "  n=$(echo \"$req\" | awk '{ print $2 }')\n  sum=$(echo \"$req\" | awk '{ print $3 }')\n", None),
    ("A13", "a failure is not told", '    hades_request_result "boot: failed (BootNext', '    : "boot: failed (BootNext',
     {"a yes, the firmware does not take it: the start goes on"}),
    ("A15", "with Secure Boot, what a release before 3.0 kept counts", '    4) [ "$HADES_DRIVE_SB" != yes ] || return 0 ;;\n',
     "    4) ;;\n", {"what a release before 3.0 kept, with Secure Boot: not to the seal", "the same, asked for: asked again"}),
    ("A14", "a request that stays", "  rm -f /sysroot/storage/.hades-requests/boot\n", "", None),
]

STAND_INS = r'''
LIVE=no FLASH_NETBOOT="" HADES_INSTALLER="" HADES_FIRST_START="" HADES_SEAL_SKIP="" HADES_SEAL_LINE="" HADES_SYS_UP=""
HADES_LINE=in_menus HADES_LINE_DEFAULT=yes HADES_ENTRY_HIDES=yes HADES_RESET_DONE="" HADES_RESET_RESULT="" HADES_REQ_RESTART=""
HADES_RESTART_SAY="" HADES_MENUS_BEFORE=same HADES_LIVE_STORAGE=@/live HADES_SB_SLOT=/storage/slot HADES_SB_SLOT_DIR=/storage
HADES_DRIVE_FILE=""
mount() {
  echo "mount $*" >>@/mounts.log
  case "$*" in
    "-o remount,rw @/sysroot/flash") [ ! -e @/flash-fails ] && chmod 755 @/sysroot/flash ;;
    "-o remount,ro @/sysroot/flash") chmod 555 @/sysroot/flash ;;
    "-o remount,rw @/sysroot/sys/firmware/efi/efivars") sed -i 's| efivarfs ro| efivarfs rw|' @/mounts ;;
    "-o remount,ro @/sysroot/sys/firmware/efi/efivars") sed -i 's| efivarfs rw| efivarfs ro|' @/mounts ;;
    *) echo "mount: not expected: $*" >>@/unexpected; return 1 ;;
  esac
}
umount() { :; }
sync() { :; }
usleep() { :; }
the_busybox() {
  case "$1" in
    mountpoint) return 0 ;;
    reboot) echo rebooted >@/rebooted; exit 0 ;;
  esac
}
hades_early_drop() { :; }
hades_system_up() { HADES_SYS_UP="$SYSTEM_UP tmp run sys proc dev "; }
hades_system_down() { :; }
hades_system() {
  if [ "$1 $2" = "/bin/sh /usr/lib/libreelec/hades-bootnext" ]; then
    shift 2
    @IMAGE@ env -i PATH=@BIN@ LC_ALL=C TMPDIR=@/tmp HADES_EFIVARS=@/vars HADES_SEAL=@/no-seal HADES_TEST_KMSG=@/kmsg-bootnext \
      HADES_TEST_MOUNTS=@/mounts @IMAGE@ sh @/hades-bootnext "$@"
  else
    echo "hades_system: not expected: $*" >>@/unexpected
    return 1
  fi
}
hades_confirm() {
  echo "$1${2:+ $2}" >>@/asked
  return $(cat @/answer)
}
hades_stop() { echo "stopped: $1" >>@/unexpected; exit 1; }
hades_seal_say() { echo "hades-seal: $1" >>@/kmsg; }
hades_sb_say() { :; }
hades_seal_chores() { :; }
hades_reset_hide() { :; }
hades_scripts_ask() { :; }
hades_drive_setup() { HADES_DRIVE_SB=$SECURE_BOOT; }
hades_with_efivars() { "$@" @/vars; }
hades_sb_renew() { :; }
hades_menus_sum() { cat @/menus; }
hades_menu_label() { :; }
hades_sb_slot_state() { echo empty; }
hades_drive_keep() { :; }
hades_drive_first() { :; }
hades_clean_start() { :; }
hades_autorun() { :; }
hades_writable_partitions() { :; }
hades_key_copies() { :; }
hades_live_storage() { return 1; }
'''


def extract(source):
    """the functions and the variables of the init that take part, their absolute paths under @"""
    out = []
    for name in VARIABLES:
        found = re.findall(r"^%s=.*$" % name, source, re.M)
        if len(found) != 1:
            sys.exit("boot_allow_test: %d of the variable %s in the init" % (len(found), name))
        out += found
    for name in FUNCTIONS:
        found = re.findall(r"^%s\(\) \{\n.*?^\}$" % name, source, re.M | re.S)
        if len(found) != 1:
            sys.exit("boot_allow_test: %d of the function %s in the init" % (len(found), name))
        out += found
    text = "\n".join(out)
    owner = "awk '{ print $5 }')\" = 0 ]"
    if text.count(owner) != 1:
        sys.exit("boot_allow_test: the owner of a request is not looked at as before")
    text = text.replace(owner, owner.replace("= 0 ]", "= %d ]" % os.getuid()))
    text = text.replace("/usr/bin/busybox ", "the_busybox ")
    text = re.sub(r"(?<![\w$}/.@%-])/(sysroot|sys|proc|tmp|dev|flash|storage)(?=[/\s\"';)]|$)(?!/null)", r"@/\1", text)
    # (what is a path of the system that runs, not of the init)
    return text.replace("${HADES_SB_SLOT#@/storage}", "${HADES_SB_SLOT#/storage}")


def script_of_image():
    text = BOOTNEXT.read_text(encoding="utf-8")
    for old, new, times in (("KMSG=/dev/kmsg", 'KMSG="$HADES_TEST_KMSG"', 1), ("/proc/mounts", '"$HADES_TEST_MOUNTS"', 3)):
        if text.count(old) != times:
            sys.exit("boot_allow_test: %d of %r in hades-bootnext, %d expected" % (text.count(old), old, times))
        text = text.replace(old, new)
    return text


def run(case, functions, script, where):
    """what is wrong in one case, nothing when it is right"""
    folder = WORK / where / ("run-%d" % CASES.index(case))
    variables, flash = folder / "vars", folder / "sysroot/flash"
    requests = folder / "sysroot/storage/.hades-requests"
    for d in (variables, flash, requests, folder / "tmp", folder / "proc", folder / "dev", folder / "sys/firmware/efi",
              folder / "sys/kernel/security/hades", folder / "sysroot/sys/firmware/efi"):
        d.mkdir(parents=True)
    for d in (folder / "sys/firmware/efi/efivars", folder / "sysroot/sys/firmware/efi/efivars"):
        d.symlink_to(variables)
    (folder / "sys/kernel/security/lockdown").write_text("")
    (folder / "sys/kernel/security/hades/seal").write_text("")

    def var(name):
        return variables / ("%s-%s" % (name, GLOBAL))

    if case.uefi:
        for n, blob in case.options.items():
            var("Boot%04X" % n).write_bytes(blob)
        var("BootOrder").write_bytes(numbers(*case.order))
        var("BootCurrent").write_bytes(numbers(3))
    before = {p.name: p.read_bytes() for p in variables.iterdir()}
    want = dict(before)
    if case.next is not None:
        want[var("BootNext").name] = numbers(case.next)
    for name, text in case.requests.items():
        if case.link:
            (folder / "victim").write_text(text)
            (requests / name).symlink_to(folder / "victim")
        else:
            (requests / name).write_text(text)
    allowed = flash / "hades-boot-allowed"
    if case.before and case.old:
        allowed.write_text(case.before)
    elif case.before:
        subprocess.run([VERITY, "put", flash, allowed.name], input=case.before, text=True, check=True)
    (folder / "proc/mounts").write_text("/dev/sdx1 %s vfat ro,noatime 0 0\n" % flash)
    if case.flash_fails:
        (folder / "flash-fails").write_text("")
    (folder / "answer").write_text("0" if case.yes else "1")
    (folder / "menus").write_text(case.menus)
    (folder / "mounts").write_text("/dev/sdx1 /flash vfat ro 0 0\n/dev/sdx2 /storage ext4 rw 0 0\n"
                                   "efivarfs %s efivarfs ro 0 0\n" % variables)
    (folder / "hades-bootnext").write_text(script)
    text = (STAND_INS + functions + '\nhades_seal_prepare\necho "$HADES_SEAL_LINE" >@/line\n').replace(
        "@IMAGE@", str(IMAGE)).replace("@BIN@", str(WORK / "bin-image")).replace("@/", str(folder) + "/")
    (folder / "start").write_text(text)
    flash.chmod(0o555)
    if case.frozen:
        variables.chmod(0o555)
    try:
        done = subprocess.run([str(INITRAMFS), "sh", str(folder / "start")], cwd=folder,
                              env={"PATH": str(WORK / "bin-initramfs"), "LC_ALL": "C",
                                   "SECURE_BOOT": "yes" if case.sb else "no", "SYSTEM_UP": "efivars" if case.uefi else ""},
                              stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=60)
    finally:
        mode = flash.stat().st_mode & 0o777
        flash.chmod(0o755)
        variables.chmod(0o755)

    def lines(p):
        return p.read_text().splitlines() if p.exists() else []

    wrong = []
    if done.stderr:
        wrong.append("it says on the standard error: " + done.stderr.strip()[:300])
    if lines(folder / "unexpected"):
        wrong.append("; ".join(lines(folder / "unexpected")))
    if lines(folder / "asked") != case.asked:
        wrong.append("asked: %r" % lines(folder / "asked"))
    there = sorted(p.name for p in flash.iterdir())
    text = allowed.read_text() if there else ""
    if text.startswith("hades-decision "):
        text = subprocess.run([VERITY, "get", flash, allowed.name], capture_output=True, text=True).stdout
    copies = [] if not case.allowed else [allowed.name] if case.old else [allowed.name, allowed.name + ".2"]
    if text != case.allowed or there != copies:
        wrong.append("allowed: %r in %r" % (text, there))
    if lines(requests / "result") != case.results:
        wrong.append("the settings are told %r" % lines(requests / "result"))
    if {p.name for p in requests.iterdir()} - {"result"} != case.left:
        wrong.append("the requests that are left: %r" % sorted(p.name for p in requests.iterdir()))
    if {p.name: p.read_bytes() for p in variables.iterdir()} != want:
        wrong.append("the variables of the firmware are not as they should be")
    seal = None
    if not (folder / "rebooted").exists():
        line = (lines(folder / "line") or ["(none)"])[0]
        found = re.findall(r"(?:^| )bootnext=(\S*)", line)
        seal = found[0] if len(found) == 1 else "" if not found and line.startswith("flash=") else "bad line " + line
        if seal and not re.fullmatch(r"[0-9A-F]{4}(,[0-9A-F]{4}){0,9}", seal):
            wrong.append("the kernel would not take the list of the seal")
        if lines(folder / "sys/kernel/security/hades/seal") != ["check " + line]:
            wrong.append("the line that the kernel checks is another one")
    if seal != case.seal:
        wrong.append("the seal: %r" % seal)
    if mode != 0o555 or " efivarfs ro" not in (folder / "mounts").read_text():
        wrong.append("the boot partition or the variables are left writable")
    if case.log and case.log not in lines(folder / "kmsg"):
        wrong.append("the kernel log does not say it: %r" % lines(folder / "kmsg"))
    if [p for p in folder.rglob("pwned")]:
        wrong.append("the name of an entry was run by a shell")
    if [p for p in (folder / "tmp").iterdir() if p.name not in ("bootnext", "hades-verity.log")]:
        wrong.append("it leaves %r" % [p.name for p in (folder / "tmp").iterdir()])
    return wrong


def main():
    if os.getuid() == 0:
        sys.exit("boot_allow_test: not as root (a folder that cannot be written is part of it)")
    shutil.rmtree(WORK, ignore_errors=True)
    for name, busybox in (("bin-initramfs", INITRAMFS), ("bin-image", IMAGE)):
        (WORK / name).mkdir(parents=True)
        for applet in subprocess.run([str(busybox), "--list"], capture_output=True, text=True, check=True).stdout.split():
            (WORK / name / applet).symlink_to(busybox)
    (WORK / "bin-initramfs/hades-verity").symlink_to(VERITY)
    # (chmod is of the stand-ins, not of the init: the busybox of the initramfs has none)
    if not (WORK / "bin-initramfs/chmod").exists():
        (WORK / "bin-initramfs/chmod").symlink_to("/usr/bin/chmod")
    blkid = WORK / "bin-image/blkid"
    if blkid.is_symlink():
        blkid.unlink()
    blkid.write_text('#!%s sh\n[ "$*" = "-o value -s PARTUUID /dev/sdx1" ] && echo %s\n' % (IMAGE, ESP["hades"]))
    blkid.chmod(0o755)
    names = [c.name for c in CASES]
    assert len(set(names)) == len(names)
    source, script = INIT.read_text(encoding="utf-8"), script_of_image()
    pool = ThreadPoolExecutor(8)
    failed = 0

    def every(text, where):
        functions = extract(text)
        result = list(zip(CASES, pool.map(lambda case: run(case, functions, script, where), CASES)))
        shutil.rmtree(WORK / where, ignore_errors=True)
        return result

    for case, wrong in every(source, "init"):
        failed += bool(wrong)
        print(("FAIL: %s: %s" % (case.name, "; ".join(wrong))) if wrong else "ok: " + case.name, flush=True)
    for name, what, old, new, expected in MUTATIONS:
        if source.count(old) != 1:
            print("FAIL: mutation %s (%s) does not apply: %d places" % (name, what, source.count(old)))
            failed += 1
            continue
        caught = {case.name for case, wrong in every(source.replace(old, new), name) if wrong}
        good = caught == expected if expected else bool(caught)
        failed += not good
        print("%s: mutation %s caught (%s): %s" % ("ok" if good else "FAIL", name, what, "; ".join(sorted(caught))
                                                    or "nothing fails"), flush=True)
    shutil.rmtree(WORK, ignore_errors=True)
    print("ALL PASSED" if not failed else "%d FAILED" % failed)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
