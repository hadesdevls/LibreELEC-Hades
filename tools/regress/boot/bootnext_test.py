#!/usr/bin/env python3
"""The next start of the PC, chosen once (projects/Generic/filesystem/usr/lib/libreelec/hades-bootnext).

The script of the tree is run by the shell and the applets of the busybox of the image on a folder of variables made
here, as efivarfs shows them: "Restart into Windows", "Restart into another system", the request for a system that the
seal does not let BootNext name yet, and the restart that comes back to this system, also past the menu of the systems
that GRUB may have (.hades-back in the storage). What it says is compared line by line, and every variable of the folder byte by byte: nothing but BootNext may ever change. The firmware of this PC, its
kernel log and its mounts are not touched: the only two paths that the script does not take from the environment are
given files of the test.

usage: bootnext_test.py <busybox of the image> <hades-bootnext> <work folder>
"""
import hashlib
import os
import shutil
import struct
import subprocess
import sys
import uuid
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

BUSYBOX, SCRIPT, WORK = Path(sys.argv[1]).resolve(), Path(sys.argv[2]), Path(sys.argv[3]).resolve()
GLOBAL = "8be4df61-93ca-11d2-aa0d-00e098032b8c"
APPLETS = "awk cat cut dd mkdir mv od rm sed sh sha256sum tr wc".split()

ESP_WINDOWS = "11111111-2222-4333-8444-555555555555"
ESP_STEAM = "a1b2c3d4-e5f6-4789-8abc-def012345678"
ESP_LINUX = "0f1e2d3c-4b5a-4697-9887-a6b5c4d3e2f1"
ESP_HADES = "deadbeef-0102-4304-8506-0708090a0b0c"
MBR_LINUX = "90ab12cd-02"  # signature 0x90ab12cd, partition 2


def numbers(*words):
    return struct.pack("<I%dH" % len(words), 7, *words)


def node(kind, sub, data):
    return struct.pack("<BBH", kind, sub, 4 + len(data)) + data


def disk(part, number=1):
    """the node of a partition: of a GPT by its identifier, of an MBR by the signature of the disk"""
    head = struct.pack("<IQQ", number, 2048, 1048576)
    if len(part) == 36:
        return node(4, 1, head + uuid.UUID(part).bytes_le + b"\2\2")
    signature, n = part.split("-")
    head = struct.pack("<IQQ", int(n, 16), 2048, 1048576)
    return node(4, 1, head + struct.pack("<I", int(signature, 16)) + bytes(12) + b"\1\1")


def path(text):
    return node(4, 4, (text + "\0").encode("utf-16-le"))


def option(name, *nodes, attributes=1, raw_length=None):
    """an EFI_LOAD_OPTION, the 4 bytes of attributes of efivarfs first"""
    way = b"".join(nodes) + b"\x7f\xff\4\0"
    length = len(way) if raw_length is None else raw_length
    return struct.pack("<IIH", 7, attributes, length) + (name + "\0").encode("utf-16-le") + way


PCI = node(2, 1, b"\xd0\x41\x03\x0a\0\0\0\0") + node(1, 1, b"\0\2")
WINDOWS = option("Windows Boot Manager", disk(ESP_WINDOWS), path(r"\EFI\Microsoft\Boot\bootmgfw.efi"))
STEAM = option("SteamOS", PCI, disk(ESP_STEAM), path(r"\EFI\steamos\steamcl.efi"))
FEDORA = option("Fedora", disk(ESP_LINUX), path(r"\EFI\fedora\shimx64.efi"))
HADES = option("UEFI: HIKSEMI, Partition 1", disk(ESP_HADES), path(r"\EFI\BOOT\BOOTX64.EFI"))
HADES_USB = option("UEFI: HIKSEMI", PCI)

BASE = {0x0000: WINDOWS, 0x0001: STEAM, 0x0002: FEDORA, 0x0003: HADES}


def sum_of(blob):
    return hashlib.sha256(blob).hexdigest()


def line(n, blob, name, state="yes"):
    return "other=%04X|%s|%s|%s" % (n, sum_of(blob), state, name)


STEAM_LINE = line(1, STEAM, "SteamOS")
FEDORA_LINE = line(2, FEDORA, "Fedora")
STEAM_SUM = sum_of(STEAM)


def seal(*entries):
    """what /sys/kernel/security/hades/seal says once sealed (security/hades/seal.c)"""
    return ("sealed\nflash=1a2b3c4d-0001-4000-8000-000000000001\nstorage=1a2b3c4d-0002-4000-8000-000000000002\nwritable=\n"
            "bootnext=%s\nslot=none\ndrive=closed\ncopies=0\nsecureboot=no\nfirmware=/usr/lib/firmware\n"
            % ",".join("%04X" % n for n in entries))


SEALED = seal(3, 0)  # (this system and Windows, as always)
SEALED_STEAM = seal(3, 0, 1)
OPEN = "unsealed\nsecureboot=no\n"


class Case:
    """one run: the variables before, the command, what it must say, its exit status, and BootNext and the request for
    the init after it"""

    def __init__(self, name, command, says, code=0, options=BASE, order=None, current=3, pending=None, after="same",
                 seal=None, mount="rw", own=ESP_HADES, exact=False, never=(), log=None, frozen=False, storage="ext4",
                 requests=None, left=None, menu=False, mark=None, marked=False):
        self.name, self.command, self.says, self.code = name, command.split(), says, code
        self.options, self.current, self.pending, self.after = options, current, pending, after
        self.order = sorted(options) if order is None else order
        self.seal, self.mount, self.own, self.exact, self.never, self.log = seal, mount, own, exact, never, log
        self.frozen, self.storage, self.requests, self.left = frozen, storage, requests, left
        # the menu of the systems is on; .hades-back before ("link": a link to another file), and whether it is there after
        self.menu, self.mark, self.marked = menu, mark, marked


def with_entry(n, blob):
    return {**BASE, n: blob}


def not_offered(name, blob, n=5, **more):
    """an entry that is not one of another system: not on the list, and refused when it is asked for all the same"""
    says = [STEAM_LINE, FEDORA_LINE]
    common = dict(options=with_entry(n, blob), never=("other=%04X" % n,), **more)
    return [
        Case(name + ", listed", "status", says, **common),
        Case(name + ", asked for", "other %04X %s" % (n, sum_of(blob)), ["error=no-such-entry"], 1,
             options=common["options"], **more),
    ]


CHANGED = option("SteamOS", PCI, disk(ESP_STEAM), path(r"\EFI\other\loader.efi"))
MBR = option("Debian|12 \u00e9", disk(MBR_LINUX), path(r"\EFI\debian"), path(r"\grubx64.efi"))
SECOND = option("SteamOS again", PCI, disk(ESP_STEAM), path(r"\efi\STEAMOS\steamcl.efi"))
TWIN = option("SteamOS", PCI, disk(ESP_LINUX), path(r"\EFI\steamos\steamcl.efi"))
RECOVERY = option("SteamOS", PCI, disk(ESP_LINUX), path(r"\EFI\steamos\recovery.efi"))
NAMELESS = option("", disk(ESP_LINUX), path(r"\EFI\arch\grubx64.efi"))
CYRILLIC = option("\u041b\u0438\u043d\u0443\u043a\u0441 \u041e\u0421", disk(ESP_LINUX), path(r"\EFI\alt\shimx64.efi"))
LONG = option("  A name of a system that goes on and on for longer than a menu is wide ", disk(ESP_LINUX),
              path(r"\EFI\long\x.efi"))
LONG_FILE = option("", disk(ESP_LINUX), path("\\EFI\\" + "a" * 60 + r"\loader.efi"))

CASES = [
    # what Kodi reads, all of it and in this order: the keys of 2.0 first, as they were
    Case("the whole answer", "status --save",
         ["uefi=yes", "current=0003", "current_name=UEFI: HIKSEMI, Partition 1", "order=0000 0001 0002 0003",
          "next=0000", "next_name=Windows Boot Manager", "windows=0000", "windows_name=Windows Boot Manager",
          "writable=yes", STEAM_LINE, FEDORA_LINE], exact=True,
         log='other systems for one start: Boot0001 "SteamOS" (can be set), Boot0002 "Fedora" (can be set)'),
    Case("no other system", "status --save",
         ["uefi=yes", "current=0003", "current_name=UEFI: HIKSEMI, Partition 1", "order=0000 0003", "next=0000",
          "next_name=Windows Boot Manager", "windows=0000", "windows_name=Windows Boot Manager", "writable=yes"],
         options={0: WINDOWS, 3: HADES}, exact=True),
    Case("another system and no Windows", "status", ["windows=", STEAM_LINE], 1, options={1: STEAM, 3: HADES}),
    Case("an MBR disk, two nodes of the file, a name with other characters", "status",
         [line(6, MBR, "Debian/12 ?")], options=with_entry(6, MBR)),
    Case("a USB drive started by an entry with no partition", "status", [STEAM_LINE, FEDORA_LINE],
         options=with_entry(3, HADES_USB)),
    Case("the firmware does not say where this start came from", "status", ["current=", STEAM_LINE], current=None,
         never=("other=0003",)),
    # what people read
    Case("one name, two files: the file as well", "status",
         [line(1, STEAM, r"SteamOS (\EFI\steamos\steamcl.efi)"), FEDORA_LINE,
          line(6, RECOVERY, r"SteamOS (\EFI\steamos\recovery.efi)")], options=with_entry(6, RECOVERY)),
    Case("one name and one file on two disks: the number as well", "status",
         [line(1, STEAM, r"SteamOS (\EFI\steamos\steamcl.efi) Boot0001"), FEDORA_LINE,
          line(6, TWIN, r"SteamOS (\EFI\steamos\steamcl.efi) Boot0006")], options=with_entry(6, TWIN)),
    Case("no name: the file", "status", [line(6, NAMELESS, r"\EFI\arch\grubx64.efi")], options=with_entry(6, NAMELESS)),
    Case("a name that cannot be read: the file", "status", [line(6, CYRILLIC, r"\EFI\alt\shimx64.efi")],
         options=with_entry(6, CYRILLIC)),
    Case("a long name", "status", [line(6, LONG, "A name of a system that goes on and on")], options=with_entry(6, LONG)),
    Case("a long file", "status", [line(6, LONG_FILE, "..." + "a" * 34 + r"\loader.efi")],
         options=with_entry(6, LONG_FILE)),
    # the seal: what it lets BootNext name, and what a person has to allow first
    Case("sealed, nobody allowed any", "status --save",
         ["windows=0000", line(1, STEAM, "SteamOS", "ask"), line(2, FEDORA, "Fedora", "ask")], seal=SEALED,
         log='other systems for one start: Boot0001 "SteamOS" (asked for at the computer first), '
             'Boot0002 "Fedora" (asked for at the computer first)'),
    Case("sealed, one allowed", "status", [STEAM_LINE, line(2, FEDORA, "Fedora", "ask")], seal=SEALED_STEAM),
    Case("sealed, the storage in memory", "status", [STEAM_LINE, line(2, FEDORA, "Fedora", "no")], seal=SEALED_STEAM,
         storage="tmpfs"),
    Case("not sealed", "status", [STEAM_LINE, FEDORA_LINE], seal=OPEN),
    Case("not sealed, the storage in memory", "status", [STEAM_LINE, FEDORA_LINE], seal=OPEN, storage="tmpfs"),
    Case("read-only", "status", ["writable=no", line(1, STEAM, "SteamOS", "no"), line(2, FEDORA, "Fedora", "no")], 1,
         mount="ro"),
    Case("read-only and sealed", "status", ["writable=no", line(1, STEAM, "SteamOS", "no")], 1, mount="ro",
         seal=SEALED_STEAM),
    Case("no UEFI", "status --save", ["uefi=no"], 1, options={}, current=None, exact=True),
    # the choice
    Case("another system", "other 0001 " + STEAM_SUM, ["bootnext=0001"], after=1, exact=True,
         log='the next start, and only that one, starts another system: BootNext=0001 "SteamOS"'),
    Case("the last of the list", "other 0002 " + sum_of(FEDORA), ["bootnext=0002"], after=2),
    Case("in place of an earlier choice", "other 0001 " + STEAM_SUM, ["bootnext=0001"], pending=0, after=1),
    Case("the entry says something else now", "other 0001 " + STEAM_SUM, ["error=no-such-entry"], 1,
         options=with_entry(1, CHANGED)),
    Case("its number is of another entry now", "other 0002 " + STEAM_SUM, ["error=no-such-entry"], 1),
    Case("it is out of the boot order", "other 0001 " + STEAM_SUM, ["error=no-such-entry"], 1, order=[0, 2, 3]),
    Case("no number", "other", ["error=no-such-entry"], 1),
    Case("no sum", "other 0001", ["error=no-such-entry"], 1),
    Case("sealed, allowed", "other 0001 " + STEAM_SUM, ["bootnext=0001"], seal=SEALED_STEAM, after=1),
    Case("sealed, not allowed", "other 0002 " + sum_of(FEDORA), ["error=not-allowed"], 1, seal=SEALED_STEAM,
         log='another system not set for the next start: the system is sealed, and nobody allowed Boot0002 "Fedora" at '
             'the computer'),
    Case("read-only: refused", "other 0001 " + STEAM_SUM, ["error=read-only"], 1, mount="ro"),
    Case("no UEFI: refused", "other 0001 " + STEAM_SUM, ["error=not-uefi"], 1, options={}, current=None),
    Case("the firmware does not take it", "other 0001 " + STEAM_SUM, ["error=not-written"], 1, frozen=True),
    # the request for the init, which asks a person at the computer
    Case("asked for", "allow 0001 " + STEAM_SUM, ["request=0001"], seal=SEALED, exact=True,
         left="allow 0001 %s\n" % STEAM_SUM,
         log='the next start asks at the computer whether this system may start Boot0001 "SteamOS"'),
    Case("asked for in place of an earlier request", "allow 0002 " + sum_of(FEDORA), ["request=0002"], seal=SEALED,
         requests="old", left="allow 0002 %s\n" % sum_of(FEDORA)),
    Case("asked for, a link in the place of the request", "allow 0001 " + STEAM_SUM, ["request=0001"], seal=SEALED,
         requests="link", left="allow 0001 %s\n" % STEAM_SUM),
    Case("asked for, a link in the place of the folder", "allow 0001 " + STEAM_SUM, ["error=not-written"], 1,
         seal=SEALED, requests="folder-link"),
    Case("asked for, the entry changed", "allow 0001 " + STEAM_SUM, ["error=no-such-entry"], 1, seal=SEALED,
         options=with_entry(1, CHANGED)),
    Case("asked for, no sum", "allow 0001", ["error=no-such-entry"], 1, seal=SEALED),
    Case("asked for, allowed already", "allow 0001 " + STEAM_SUM, ["error=not-asked"], 1, seal=SEALED_STEAM),
    Case("asked for, not sealed", "allow 0001 " + STEAM_SUM, ["error=not-asked"], 1, seal=OPEN),
    Case("asked for, the storage in memory", "allow 0001 " + STEAM_SUM, ["error=not-asked"], 1, seal=SEALED,
         storage="tmpfs"),
    Case("asked for, read-only", "allow 0001 " + STEAM_SUM, ["error=read-only"], 1, seal=SEALED, mount="ro"),
    Case("asked for, no UEFI", "allow 0001 " + STEAM_SUM, ["error=not-uefi"], 1, options={}, current=None, seal=SEALED),
    *not_offered("Windows", option("Windows", disk(ESP_LINUX), path(r"\EFI\Microsoft\Boot\bootmgfw.efi"))),
    *not_offered("a tool of Windows", option("Recovery", disk(ESP_LINUX), path(r"\EFI\Microsoft\Recovery\x.efi"))),
    *not_offered("a disk", option("UEFI OS", disk(ESP_LINUX), path(r"\EFI\Boot\BootX64.efi"))),
    *not_offered("the firmware updater of a Linux",
                 option("Linux-Firmware-Updater", disk(ESP_LINUX), path(r"\EFI\fedora\fwupdx64.efi"))),
    *not_offered("the network", option("UEFI: PXE IPv4", PCI)),
    *not_offered("a file with no partition", option("Shell", PCI, path(r"\EFI\tools\shell.efi"))),
    *not_offered("an entry that is off", option("Old", disk(ESP_LINUX), path(r"\EFI\old\grub.efi"), attributes=0)),
    *not_offered("an application of the firmware",
                 option("Setup", disk(ESP_LINUX), path(r"\EFI\setup\setup.efi"), attributes=0x101)),
    *not_offered("the partition of this system", option("Hades", disk(ESP_HADES), path(r"\EFI\hades\grub.efi"))),
    *not_offered("the partition of this system, from the entry of this start",
                 option("Hades", disk(ESP_HADES), path(r"\EFI\hades\grub.efi")), own=None),
    *not_offered("a second entry of the same file", SECOND),
    *not_offered("an entry that does not hold together",
                 option("Broken", disk(ESP_LINUX), path(r"\EFI\broken\x.efi"), raw_length=4000)),
    Case("the partition of this system, where the entry of this start has none", "status", [STEAM_LINE],
         options={**BASE, 3: HADES_USB, 5: option("Hades", disk(ESP_HADES), path(r"\EFI\hades\grub.efi"))},
         never=("other=0005",)),
    Case("the entry of this start is not another system", "status", [STEAM_LINE],
         options=with_entry(3, option("Hades", disk(ESP_LINUX), path(r"\EFI\hades\grub.efi"))), own=None,
         never=("other=0003", "other=0002")),
    # Windows, as in 2.0
    Case("Windows once", "windows", ["bootnext=0000"], order=[3, 1, 0], after=0, exact=True),
    Case("Windows while sealed", "windows", ["bootnext=0000"], seal=SEALED, after=0),
    Case("no Windows", "windows", ["error=no-windows-entry"], 1, options={1: STEAM, 3: HADES}),
    Case("Windows, read-only", "windows", ["error=read-only"], 1, mount="ro"),
    Case("Windows, not UEFI", "windows", ["error=not-uefi"], 1, options={}, current=None),
    Case("Windows, not taken", "windows", ["error=not-written"], 1, frozen=True),
    # the restart that comes back to this system
    Case("first already", "again", ["bootnext=none"], order=[3, 0], exact=True),
    Case("back to this system", "again", ["bootnext=0003"], after=3),
    Case("back to this system, which is not in the boot order", "again", ["bootnext=0003"], order=[0, 1], after=3),
    Case("the restart of the menu, nothing chosen", "again --keep-chosen", ["bootnext=0003"], after=3),
    Case("the restart of the menu, another system chosen", "again --keep-chosen", ["bootnext=none", "kept=0001"],
         pending=1, exact=True),
    Case("the restart of the menu, Windows chosen", "again --keep-chosen", ["bootnext=none", "kept=0000"], pending=0),
    Case("the restart of the menu, this system chosen", "again --keep-chosen", ["bootnext=none"], pending=3, exact=True),
    Case("the shutdown, nothing chosen", "again --shut-down", ["bootnext=0003"], after=3),
    Case("the shutdown, this system first", "again --shut-down", ["bootnext=none"], order=[3, 0], exact=True),
    Case("the shutdown, another system chosen", "again --shut-down", ["bootnext=none", "kept=0001"], pending=1, exact=True),
    Case("the shutdown, no entry of this start", "again --shut-down", ["error=no-current-entry"], 1, current=None),
    Case("the shutdown, read-only", "again --shut-down", ["error=not-written"], 1, mount="ro"),
    Case("an update takes the place of a choice", "again", ["bootnext=0003"], pending=1, after=3),
    Case("no entry of this start", "again", ["error=no-current-entry"], 1, current=None),
    Case("back, read-only", "again", ["error=not-written"], 1, mount="ro"),
    # and the menu of the systems, where it is on
    Case("the menu is on: back to this system, past it", "again", ["bootnext=0003"], after=3, menu=True, marked=True),
    Case("the menu is on, this system first: past it too", "again --keep-chosen", ["bootnext=none"], order=[3, 0], exact=True,
         menu=True, marked=True),
    Case("the menu is on, another system chosen: not past it", "again --keep-chosen", ["bootnext=none", "kept=0001"], pending=1,
         menu=True, mark="old"),
    Case("the menu is on: the start after a shutdown shows it", "again --shut-down", ["bootnext=0003"], after=3, menu=True,
         mark="old"),
    Case("the menu is on, this system first: shown too", "again --shut-down", ["bootnext=none"], order=[3, 0], exact=True,
         menu=True, mark="old"),
    Case("the menu is on, Windows chosen", "windows", ["bootnext=0000"], after=0, menu=True, mark="old"),
    Case("the menu is on, another system asked for", "other 0001 " + STEAM_SUM, ["bootnext=0001"], after=1, menu=True, mark="old"),
    Case("the menu is on, the firmware does not take it: no file is left", "again", ["error=not-written"], 1, mount="ro", menu=True),
    Case("the menu is on, the storage in memory", "again", ["bootnext=0003"], after=3, menu=True, storage="tmpfs"),
    Case("the menu is on, a link in the place of the file", "again", ["bootnext=0003"], after=3, menu=True, mark="link", marked=True),
    Case("the menu is off: a file of before goes", "again", ["bootnext=0003"], after=3, mark="old"),
    Case("no such command", "steam", ["usage: hades-bootnext status [--save] | windows | other NNNN SUM | "
                                      "allow NNNN SUM | again [--keep-chosen | --shut-down]"], 1, exact=True),
]

# (each must make the cases named fail, and no other)
MUTATIONS = [
    ("B1", "the seal is not looked at", "  if sealed; then\n    now=ask", "  if false; then\n    now=ask",
     {"sealed, nobody allowed any", "sealed, one allowed", "sealed, the storage in memory", "sealed, not allowed",
      "asked for", "asked for in place of an earlier request", "asked for, a link in the place of the request",
      "asked for, a link in the place of the folder"}),
    ("B2", "what nobody allowed is chosen", 'if [ "$STATE_OF" != yes ]; then', "if false; then", {"sealed, not allowed"}),
    ("B3", "an entry that changed since it was listed is taken", '[ "$n" = "$1" ] && [ "$sum" = "$2" ]',
     '[ "$n" = "$1" ]', {"the entry says something else now", "its number is of another entry now",
                         "asked for, the entry changed"}),
    ("B4", "the partition of this system is not asked for", "    own=$(own_partition)\n", '    own=""\n',
     {"the partition of this system, where the entry of this start has none"}),
    ("B5", "nor read from the entry of this start", '    [ -n "$CURRENT" ] && here=$(field "$(entry "$CURRENT")" 5)\n',
     "", {"the partition of this system, from the entry of this start, listed",
          "the partition of this system, from the entry of this start, asked for",
          "the entry of this start is not another system"}),
    ("B6", "the entries of the disks are offered", "|'\\efi\\boot\\boot'*|", "|",
     {"a disk, listed", "a disk, asked for"}),
    ("B7", "everything of Microsoft is offered", "    '\\efi\\microsoft\\'*|", "    ",
     {"the whole answer", "no other system", "sealed, nobody allowed any", "Windows, listed", "Windows, asked for",
      "a tool of Windows, listed", "a tool of Windows, asked for"}),
    ("B8", "a file twice", '  SEEN="$SEEN|', '  : "$SEEN|',
     {"a second entry of the same file, listed", "a second entry of the same file, asked for"}),
    ("B9", "the category is not looked at", 'if [ "$1" = others ] && [ "$(field "$e" 2)" = 0 ]; then',
     'if [ "$1" = others ]; then',
     {"an application of the firmware, listed", "an application of the firmware, asked for"}),
    ("B10", "a file with no partition is offered", '[ -n "$file" ] && [ -n "$part" ] || return 0',
     '[ -n "$file" ] || return 0', {"a file with no partition, listed", "a file with no partition, asked for"}),
    ("B11", "the identifier of a partition read in the order of its bytes",
     'part = hex(i + 27, i + 24) "-" hex(i + 29, i + 28)', 'part = hex(i + 24, i + 27) "-" hex(i + 29, i + 28)',
     {"the partition of this system, where the entry of this start has none"}),
    ("B12", "the boot order is written", 'f="$EFIVARS/BootNext-$GLOBAL"', 'f="$EFIVARS/BootOrder-$GLOBAL"', None),
    ("B13", "a choice made is not kept", '[ "$2" = "--keep-chosen" ]', "false",
     {"the restart of the menu, another system chosen", "the restart of the menu, Windows chosen",
      "the menu is on, another system chosen: not past it"}),
    ("B14", "what the firmware kept is not read back", '  got=$(numbers BootNext) || return 1\n  [ "$got" = "$n" ]',
     "  return 0", {"the firmware does not take it", "Windows, not taken"}),
    ("B15", "an MBR disk is no partition", "b[i + 40] == 1 && b[i + 41] == 1", "0",
     {"an MBR disk, two nodes of the file, a name with other characters"}),
    ("B16", "an entry that is off is offered", '    [ "$(field "$e" 1)" = 1 ] || continue\n', "",
     {"an entry that is off, listed", "an entry that is off, asked for"}),
    ("B17", "what the seal names is not looked at", ' || index(names, "," n[i] ",")', "",
     {"sealed, one allowed", "sealed, the storage in memory", "sealed, allowed", "asked for, allowed already"}),
    ("B18", "a request where the storage is in memory", "    storage_stays || now=no\n", "",
     {"sealed, the storage in memory", "asked for, the storage in memory"}),
    ("B19", "a name twice, without the file", 'long[i] = label[i] " (" file[i] ")"; else', "long[i] = label[i]; else",
     {"one name, two files: the file as well", "one name and one file on two disks: the number as well"}),
    ("B20", "a name and a file twice, without the number", '(twice[long[i]] > 1 ? " Boot" n[i] : "")', '""',
     {"one name and one file on two disks: the number as well"}),
    ("B21", "a name that cannot be read is shown", "name ~ /[^? ]/", 'name != ""',
     {"a name that cannot be read: the file"}),
    ("B22", "a request through a link", '  [ ! -L "$REQUESTS" ] || return 1\n', "",
     {"asked for, a link in the place of the folder"}),
    ("B23", "a request that others can read", "    umask 077\n", "    umask 022\n",
     {"asked for", "asked for in place of an earlier request", "asked for, a link in the place of the request"}),
    ("B24", "a request where none is needed", 'if [ "$STATE_OF" != ask ]; then', "if false; then",
     {"asked for, allowed already", "asked for, not sealed", "asked for, the storage in memory"}),
    ("B26", "a restart of this system stops at the menu", '    come_back $past\n    echo "bootnext=$CURRENT"\n', '    echo "bootnext=$CURRENT"\n',
     {"the menu is on: back to this system, past it", "the menu is on, a link in the place of the file",
      "the menu is off: a file of before goes", "the menu is on: the start after a shutdown shows it"}),
    ("B27", "a chosen system is passed by", '      come_back no\n      echo "bootnext=none"', '      come_back\n      echo "bootnext=none"',
     {"the menu is on, another system chosen: not past it"}),
    ("B28", "Windows chosen, and the mark stays", '    come_back no\n    echo "bootnext=$WIN"\n', '    echo "bootnext=$WIN"\n',
     {"the menu is on, Windows chosen"}),
    ("B29", "the mark of a menu that is off", '[ "$1" != no ] && [ -f "$SYSTEMS" ] && storage_stays', '[ "$1" != no ] && storage_stays', None),
    ("B30", "the mark is written through a link", '  rm -f "$BACK" 2>/dev/null\n', "", None),
    ("B25", "the firmware updater of a Linux is offered", "|*'\\fwup'*)", ")",
     {"the firmware updater of a Linux, listed", "the firmware updater of a Linux, asked for"}),
    ("B31", "the start after a shutdown passes the menu by", '    [ "$2" != "--shut-down" ] || past=no\n', "",
     {"the menu is on: the start after a shutdown shows it", "the menu is on, this system first: shown too"}),
    ("B32", "a choice made is not kept at a shutdown", '|| [ "$2" = "--shut-down" ]; }', "|| false; }",
     {"the shutdown, another system chosen"}),
]


def prepare(text):
    """the script with the kernel log and the mounts of the test"""
    for old, new, times in (("KMSG=/dev/kmsg", 'KMSG="$HADES_TEST_KMSG"', 1), ("/proc/mounts", '"$HADES_TEST_MOUNTS"', 3)):
        if text.count(old) != times:
            sys.exit("bootnext_test: %d of %r in the script, %d expected" % (text.count(old), old, times))
        text = text.replace(old, new)
    return text


def run(case, text):
    """what is wrong in one case, nothing when it is right"""
    folder = WORK / ("run-%d" % CASES.index(case))
    shutil.rmtree(folder, ignore_errors=True)
    variables = folder / "efivars"
    variables.mkdir(parents=True)
    (folder / "tmp").mkdir()

    def var(name):
        return variables / ("%s-%s" % (name, GLOBAL))

    for n, blob in case.options.items():
        var("Boot%04X" % n).write_bytes(blob)
    if case.order:
        var("BootOrder").write_bytes(numbers(*case.order))
    for name, n in (("BootCurrent", case.current), ("BootNext", case.pending)):
        if n is not None:
            var(name).write_bytes(numbers(n))
    before = {p.name: p.read_bytes() for p in variables.iterdir()}
    want = dict(before)
    if case.after != "same":
        want[var("BootNext").name] = numbers(case.after)
    (folder / "mounts").write_text("root / squashfs ro 0 0\n/dev/sdx1 /flash vfat ro 0 0\n/dev/sdx2 /storage %s rw 0 0\n"
                                   "efivarfs %s efivarfs %s 0 0\n" % (case.storage, variables, case.mount))
    requests, elsewhere = folder / "requests", folder / "elsewhere"
    elsewhere.mkdir()
    if case.requests == "folder-link":
        requests.symlink_to(elsewhere)
    elif case.requests:
        requests.mkdir(0o700)
        (elsewhere / "victim").write_text("as it was")
        if case.requests == "link":
            (requests / "boot").symlink_to(elsewhere / "victim")
        else:
            (requests / "boot").write_text("allow 0001 %s\n" % STEAM_SUM)
    was_elsewhere = {p.name: p.read_text() for p in elsewhere.iterdir()}
    if case.seal is not None:
        (folder / "seal").write_text(case.seal)
    (folder / "script").write_text(text)
    if case.frozen:
        variables.chmod(0o555)
    back, victim = folder / ".hades-back", folder / "victim-of-back"
    victim.write_text("as it was")
    if case.mark == "link":
        back.symlink_to(victim)
    elif case.mark:
        back.write_text(case.mark)
    if case.menu:
        (folder / "menu.cfg").write_text("")
    environment = {
        "PATH": str(WORK / "bin"), "LC_ALL": "C", "TMPDIR": str(folder / "tmp"), "HADES_EFIVARS": str(variables),
        "HADES_BOOTNEXT_STATE": str(folder / "state"), "HADES_SEAL": str(folder / "seal"),
        "HADES_REQUESTS": str(requests), "HADES_BACK": str(back), "HADES_SYSTEMS_MENU": str(folder / "menu.cfg"),
        "HADES_TEST_KMSG": str(folder / "kmsg"), "HADES_TEST_MOUNTS": str(folder / "mounts"),
        "OWN_PARTITION": case.own or "",
    }
    try:
        done = subprocess.run([str(BUSYBOX), "sh", str(folder / "script"), *case.command], cwd=folder, env=environment,
                              stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=20)
    finally:
        variables.chmod(0o755)
    said, wrong = done.stdout.splitlines(), []
    if done.returncode != case.code:
        wrong.append("exit status %d, not %d" % (done.returncode, case.code))
    if done.stderr:
        wrong.append("it says on the standard error: " + done.stderr.strip()[:200])
    if case.exact and said != case.says:
        wrong.append("it says %r" % said)
    wrong += ["it does not say %r: %r" % (s, said) for s in case.says if s not in said]
    wrong += ["it says %r" % s for s in said if any(s.startswith(bad) for bad in case.never)]
    if {p.name: p.read_bytes() for p in variables.iterdir()} != want:
        wrong.append("the variables of the firmware are not as they should be")
    if list((folder / "tmp").iterdir()):
        wrong.append("it leaves a file behind")
    if case.left is not None:
        boot = requests / "boot"
        if boot.is_symlink() or not boot.is_file() or boot.read_text() != case.left:
            wrong.append("the request for the init is not as it should be")
        elif boot.stat().st_mode & 0o777 != 0o600 or requests.stat().st_mode & 0o777 != 0o700:
            wrong.append("others can read the request for the init")
        if requests.is_dir() and {p.name for p in requests.iterdir()} - {"boot"}:
            wrong.append("it leaves another file with the request")
    elif case.requests is None and requests.exists():
        wrong.append("it leaves a request for the init")
    if {p.name: p.read_text() for p in elsewhere.iterdir()} != was_elsewhere:
        wrong.append("it writes through a link")
    if back.is_symlink() or back.exists() != case.marked or victim.read_text() != "as it was":
        wrong.append("the mark of a restart of this system is not as it should be")
    log = (folder / "kmsg").read_text() if (folder / "kmsg").exists() else ""
    if case.log and "hades-bootnext: " + case.log not in log.splitlines():
        wrong.append("the kernel log does not say it: %r" % log)
    if "--save" in case.command and (folder / "state").read_text().splitlines() != said:
        wrong.append("the file that Kodi reads is not what it says")
    return wrong


def main():
    if os.getuid() == 0:
        sys.exit("bootnext_test: not as root (a folder that cannot be written is part of it)")
    shutil.rmtree(WORK, ignore_errors=True)
    (WORK / "bin").mkdir(parents=True)
    for applet in APPLETS:
        (WORK / "bin" / applet).symlink_to(BUSYBOX)
    # (blkid is a program of its own in the image, and it would read a disk)
    (WORK / "bin" / "blkid").write_text('#!%s sh\n[ "$*" = "-o value -s PARTUUID /dev/sdx1" ] && [ -n "$OWN_PARTITION" ] '
                                        '&& echo "$OWN_PARTITION" | tr a-f A-F\n' % BUSYBOX)
    (WORK / "bin" / "blkid").chmod(0o755)
    source = SCRIPT.read_text(encoding="utf-8")
    names = [c.name for c in CASES]
    assert len(set(names)) == len(names)
    failed = 0
    pool = ThreadPoolExecutor(8)

    def every(text):
        return zip(CASES, pool.map(lambda case: run(case, text), CASES))

    for case, wrong in every(prepare(source)):
        failed += bool(wrong)
        print(("FAIL: %s: %s" % (case.name, "; ".join(wrong))) if wrong else "ok: " + case.name, flush=True)
    for name, what, old, new, expected in MUTATIONS:
        if source.count(old) != 1:
            print("FAIL: mutation %s (%s) does not apply: %d places" % (name, what, source.count(old)))
            failed += 1
            continue
        caught = {case.name for case, wrong in every(prepare(source.replace(old, new))) if wrong}
        good = caught == expected if expected else bool(caught)
        failed += not good
        print("%s: mutation %s caught (%s): %s" % ("ok" if good else "FAIL", name, what, "; ".join(sorted(caught))
                                                    or "nothing fails"), flush=True)
    shutil.rmtree(WORK, ignore_errors=True)
    print("ALL PASSED" if not failed else "%d FAILED" % failed)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
