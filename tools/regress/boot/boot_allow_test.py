#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Another system of the PC allowed at the computer, once, and the menu of the systems (the init of the initramfs:
hades_boot_request, hades_systems and what they take part in).

"Restart into another system" of Kodi leaves a request for one that nobody allowed yet, and the next start asks a person
before the seal. Here the functions of the init are run by the busybox of the initramfs, from hades_seal_prepare to
do_reboot, and hades-bootnext by the busybox of the image, as in a start, on the variables of a firmware made for the
test and folders for the boot partition and the storage; the rest of the start is stand-ins. Each case is one start:
what a person was asked, what is kept on the boot partition, what the settings are told, which entries go to the seal
(bootnext=), whether the computer restarts, and every variable of the firmware byte by byte. The boot partition can only
be written while the init has it writable. What is allowed is the decision hades-boot-allowed, in two copies
(hades-verity of the tree, built for this machine; with Secure Boot it has to be signed with the key of the computer,
which system_start_test.py has); before 3.0 it was one plain file.

The menu of the systems of the computer, which GRUB shows, is made by the program of the tree (hades-systems-menu) on that
same boot partition: turned on and off with a request, a yes at the computer where it is on for the first time or gets a
system that nobody allowed, and made again at a start only when the firmware, the system or what was chosen changed.

usage: boot_allow_test.py <busybox of the initramfs> <busybox of the image> <init> <hades-bootnext> <hades-verity>
                          <hades-systems-menu> <folder of the menus of today> <work folder>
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
from types import SimpleNamespace

INITRAMFS, IMAGE = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
INIT, BOOTNEXT, VERITY, WORK = Path(sys.argv[3]), Path(sys.argv[4]), Path(sys.argv[5]).resolve(), Path(sys.argv[8]).resolve()
MENU_TOOL, GRUB_CFG = Path(sys.argv[6]).resolve(), (Path(sys.argv[7]) / "EFI_BOOT_grub.cfg").read_bytes()
GLOBAL = "8be4df61-93ca-11d2-aa0d-00e098032b8c"
FUNCTIONS = ("keep_this_start hades_back do_reboot hades_request_result hades_confirm_flash hades_decision "
             "hades_flash_open hades_decision_keep hades_decision_lines hades_decision_drop hades_protection hades_protection_set "
             "hades_protection_keep hades_off hades_protection_renew hades_protection_say hades_unsealed_always "
             "hades_unsealed_renew hades_bootnext hades_boot_kept "
             "hades_boot_keep hades_boot_entries hades_boot_request hades_boot_forget hades_systems_pc hades_systems_tell "
             "hades_systems_on hades_systems_request hades_systems hades_systems_say hades_menutext_request "
             "hades_request_file hades_requests "
             "hades_seal_prepare").split()
VARIABLES = ("HADES_REQ HADES_EFIVARS HADES_UNSEALED_TEXT HADES_UNSEALED_IS HADES_UNSEALED_OLD HADES_BOOT_ALLOWED "
             "HADES_BOOT_CHOSEN HADES_PROTECTION_READ HADES_PROTECTION_OLD HADES_LEVEL HADES_NOTICES HADES_ASK "
             "HADES_ASK_NEW HADES_STORE HADES_CLEAN HADES_SYSTEMS HADES_SYSTEMS_DIR HADES_SYSTEMS_TOOL HADES_SYSTEMS_DONE "
             "HADES_BOOT_STATUS").split()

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
                 menus="same", link=False, old=False, sb=False, menu=None, films="", others="", writable=""):
        self.name, self.requests, self.before, self.yes, self.options = name, requests or {}, before, yes, options
        self.order = sorted(options) if order is None else order
        self.asked, self.seal, self.results, self.next, self.left = list(asked), seal, list(results), next_, set(left)
        self.allowed = before if allowed is None else allowed
        self.log, self.flash_fails, self.frozen, self.uefi, self.menus = log, flash_fails, frozen, uefi, menus
        self.link, self.old, self.sb, self.menu = link, old, sb, menu or Menu()
        # (the space for films of the disk, the partitions of the PC made writable, and what the seal lets be written)
        self.films, self.others, self.writable = films, others, writable


class Menu:
    """the menu of the systems in a start: what was chosen before it ("kept", without the line of the computer) and the
    menu that was made then ("was": its options), and after it what is chosen ("then": None, the same) and what is in the
    menu ("shows": the default and the systems; None: the same bytes on the boot partition; "none": no menu)"""

    def __init__(self, kept="", was=None, then=None, shows=None, pc="", note="", live=False, off=False, back=False, text=None,
                 grub=b"MZ bootentry unixtime", cfg=GRUB_CFG, signed=True):
        self.kept, self.was, self.then, self.shows, self.pc, self.note = kept, was, then, shows, pc, note
        self.live, self.off, self.back, self.text, self.grub, self.cfg = live, off, back, text, grub, cfg


def on(default, *systems):
    """the request to turn the menu on"""
    return {"systems": "on default=%s systems=%s\n" % (default, ",".join(systems))}


def chosen(default, *systems, away=False):
    return "default %s\n" % default + "".join("system %s\n" % s for s in systems) + ("away\n" if away else "")


def made(default, *systems, windows=None):
    """the options of hades-systems-menu for these systems, as the init gives them"""
    out = ["on", "--storage", STORAGE, "--default", default, "--lang", "en_gb"]
    if windows is not None:
        out += ["--windows", "%04X:%s" % (windows, sum_of(WINDOWS))]
    for n, blob, name in systems:
        out += ["--system", "%04X:%s=%s" % (n, sum_of(blob), name)]
    return out


STORAGE = "0a1b2c3d-4e5f-4a6b-8c7d-9e0f1a2b3c4d"
STEAM_IS, FEDORA_IS = sum_of(STEAM), sum_of(FEDORA)
BOTH = chosen(STEAM_IS, "windows", STEAM_IS)
BOTH_MADE = made("0001", (1, STEAM, "SteamOS"), windows=0)
BOTH_SHOWN = ["0001", "boot0001 SteamOS", "boot0000 Windows"]
NO_SYSTEMS = "systems on: not allowed (nobody allowed it at the computer)"
NOT_SYSTEMS = "systems: not a request (taken as nothing)"
WINDOWS_NEW = option("Windows Boot Manager", "windows", r"\EFI\Microsoft\Boot\bootmgfw.efi") + b"BCDOBJECT"
AS_IT_IS = dict(before=STEAM_KEPT, seal="0003,0000,0001")

PARTS = ["1a2b3c4d-0000-4000-8000-%012x" % (0xf0 + n) for n in range(17)]
CASES = [
    Case("nothing asked for, nothing allowed"),
    Case("asked for, a yes: kept, and the computer restarts into it", {"boot": allow(1, STEAM)}, yes=True,
         asked=["boot SteamOS"], allowed=STEAM_KEPT, seal=None, next_=1),
    Case("asked for, a no: nothing changes, and the settings say so", {"boot": allow(1, STEAM)}, asked=["boot SteamOS"],
         results=[NOT_ALLOWED]),
    Case("a start after it was allowed: the seal names it, nothing asked", before=STEAM_KEPT, seal="0003,0000,0001"),
    Case("the space for films: the seal lets it be written, in the entry that hides the disks too", films=PARTS[0], writable=PARTS[0]),
    Case("the space for films and a partition of the PC", films=PARTS[0], others=PARTS[1], writable=",".join(PARTS[:2])),
    Case("a partition of the PC alone", others=PARTS[1], writable=PARTS[1]),
    Case("the space for films and 15 partitions of the PC: as many as the seal takes", films=PARTS[0], others=",".join(PARTS[1:16]),
         writable=",".join(PARTS[:16])),
    Case("the space for films and 16 of the PC: those 16, as before", films=PARTS[0], others=",".join(PARTS[1:17]),
         writable=",".join(PARTS[1:17])),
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
    # the menu of the systems: turned on
    Case("menu on, a yes: SteamOS by itself", on(STEAM_IS, "windows", STEAM_IS), yes=True, asked=["systems SteamOS, Windows 34701"],
         allowed=STEAM_KEPT, seal="0003,0000,0001", results=["systems on: done"], menu=Menu(then=BOTH, shows=BOTH_SHOWN)),
    Case("menu on, a no: nothing changes", on(STEAM_IS, "windows", STEAM_IS), asked=["systems SteamOS, Windows 34701"],
         results=[NO_SYSTEMS]),
    Case("menu on, this system by itself", on("hades", "windows", STEAM_IS), yes=True, asked=["systems Windows, SteamOS 34702"],
         allowed=STEAM_KEPT, seal="0003,0000,0001", results=["systems on: done"],
         menu=Menu(then=chosen("hades", "windows", STEAM_IS), shows=["hades", "boot0001 SteamOS", "boot0000 Windows"])),
    Case("menu on, wait for a choice", on("ask", "windows", STEAM_IS), yes=True, asked=["systems Windows, SteamOS 35202"],
         allowed=STEAM_KEPT, seal="0003,0000,0001", results=["systems on: done"],
         menu=Menu(then=chosen("ask", "windows", STEAM_IS), shows=["ask", "boot0001 SteamOS", "boot0000 Windows"])),
    Case("menu on, Windows alone", on("windows", "windows"), yes=True, asked=["systems Windows 34701"], results=["systems on: done"],
         menu=Menu(then=chosen("windows", "windows"), shows=["0000", "boot0000 Windows"])),
    Case("menu on, a system that is allowed already: asked all the same", on(STEAM_IS, STEAM_IS), yes=True, **AS_IT_IS,
         asked=["systems SteamOS 34701"], results=["systems on: done"],
         menu=Menu(then=chosen(STEAM_IS, STEAM_IS), shows=["0001", "boot0001 SteamOS"])),
    Case("menu on already, another one by itself: not asked", on("windows", "windows", STEAM_IS), **AS_IT_IS,
         results=["systems on: done"], menu=Menu(BOTH, BOTH_MADE, chosen("windows", "windows", STEAM_IS), ["0000", *BOTH_SHOWN[1:]])),
    Case("menu on already, one less: not asked, and it stays allowed", on("windows", "windows"), **AS_IT_IS,
         results=["systems on: done"], menu=Menu(BOTH, BOTH_MADE, chosen("windows", "windows"), ["0000", "boot0000 Windows"])),
    Case("menu on already, one that nobody allowed: asked", on(STEAM_IS, STEAM_IS, FEDORA_IS), yes=True, before=STEAM_KEPT,
         allowed=STEAM_KEPT + FEDORA_KEPT, seal="0003,0000,0001,0002", asked=["systems SteamOS, Fedora 34701"], results=["systems on: done"],
         menu=Menu(BOTH, BOTH_MADE, chosen(STEAM_IS, STEAM_IS, FEDORA_IS), ["0001", "boot0001 SteamOS", "boot0002 Fedora"])),
    Case("menu on already, one that nobody allowed: a no, and it stays as it was", on(FEDORA_IS, STEAM_IS, FEDORA_IS), **AS_IT_IS,
         asked=["systems Fedora, SteamOS 34701"], results=[NO_SYSTEMS], menu=Menu(BOTH, BOTH_MADE, None, BOTH_SHOWN)),
    Case("menu on, an entry that changed since", on(STEAM_IS, STEAM_IS), yes=True, options={**BASE, 1: STEAM_NEW},
         results=["systems on: failed (the firmware no longer has one of them as it was)"]),
    Case("menu on, no Windows here", on("windows", "windows"), yes=True, options={1: STEAM, 3: HADES}, seal="0003",
         results=["systems on: failed (the firmware no longer has one of them as it was)"]),
    Case("menu on, the new entry of a system in place of the one of before", on("hades", sum_of(STEAM_NEW)), yes=True,
         options={**BASE, 1: STEAM_NEW}, before=STEAM_KEPT + FEDORA_KEPT, allowed=FEDORA_KEPT + kept((STEAM_NEW, "SteamOS")),
         asked=["systems SteamOS 34702"], seal="0003,0000,0001,0002", results=["systems on: done"],
         menu=Menu(then=chosen("hades", sum_of(STEAM_NEW)), shows=["hades", "boot0001 SteamOS"])),
    Case("menu on, a name that a shell would run", on(sum_of(NASTY), sum_of(NASTY)), yes=True, options={**BASE, 5: NASTY},
         asked=["systems %s 34701" % NASTY_NAME], allowed=kept((NASTY, NASTY_NAME)), seal="0003,0000,0005", results=["systems on: done"],
         menu=Menu(then=chosen(sum_of(NASTY), sum_of(NASTY)), shows=["0005", "boot0005 It s (touch pwned) touch pwned x"])),
    Case("menu on, the boot partition cannot be written", on(STEAM_IS, STEAM_IS), yes=True, flash_fails=True,
         asked=["systems SteamOS 34701"], allowed="", results=["systems on: failed (the boot partition could not keep it)"]),
    Case("menu on, a start menu that is not of Hades: off, and said", on("windows", "windows"), yes=True, asked=["systems Windows 34701"],
         results=["systems on: failed (menu)"], menu=Menu(cfg=b"menuentry 'x' {\n}\n")),
    Case("menu on, a boot loader that does not know it", on("windows", "windows"), yes=True, asked=["systems Windows 34701"],
         results=["systems on: failed (grub)"], menu=Menu(grub=b"MZ")),
    *(Case("menu, not a request: " + what, {"systems": text}, yes=True, results=[NOT_SYSTEMS]) for what, text in (
        ("nothing", ""), ("no systems", "on default=hades systems=\n"), ("another word", "yes\n"), ("no default", "on systems=windows\n"),
        ("a default that is not one of them", "on default=windows systems=%s\n" % STEAM_IS),
        ("a short sum", "on default=%s systems=%s\n" % (STEAM_IS[:-1], STEAM_IS[:-1])),
        ("a command", "on default=hades systems=$(touch pwned)\n"), ("a word more", "on default=hades systems=windows x\n"))),
    Case("menu, a link in the place of the request", on("windows", "windows"), yes=True, link=True, results=[NOT_SYSTEMS]),
    # turned off
    Case("menu off: the start menu of before, nothing asked", {"systems": "off\n"}, **AS_IT_IS, results=["systems off: done"],
         menu=Menu(BOTH, BOTH_MADE, "", "none")),
    Case("menu off, where it is off", {"systems": "off\n"}, results=["systems off: done"]),
    Case("menu off, the boot partition cannot be written", {"systems": "off\n"}, **AS_IT_IS, flash_fails=True,
         results=["systems off: failed (the boot partition could not be written)"], menu=Menu(BOTH, BOTH_MADE, None, BOTH_SHOWN)),
    # a start with it on
    Case("menu, a start: nothing is written", **AS_IT_IS, menu=Menu(BOTH, "as made here")),
    Case("menu, made anew by another version of the system", **AS_IT_IS, menu=Menu(BOTH, [*BOTH_MADE, "--mark", "0f"], None, BOTH_SHOWN)),
    Case("menu, its entry has another number", before=STEAM_KEPT, options={0: WINDOWS, 1: FEDORA, 3: HADES, 7: STEAM}, seal="0003,0000,0007",
         menu=Menu(BOTH, BOTH_MADE, None, ["0007", "boot0007 SteamOS", "boot0000 Windows"])),
    Case("menu, the entry of Windows changed: still Windows", options={**BASE, 0: WINDOWS_NEW},
         menu=Menu(chosen("windows", "windows"), made("0000", windows=0), None, ["0000", "boot0000 Windows"])),
    Case("menu, the one that starts by itself is gone: this system, said once", before=STEAM_KEPT, options={0: WINDOWS, 3: HADES},
         results=["systems away: SteamOS"],
         menu=Menu(BOTH, BOTH_MADE, chosen(STEAM_IS, "windows", STEAM_IS, away=True), ["hades", "boot0000 Windows"])),
    Case("menu, it changed its entry: the same", before=STEAM_KEPT, options={**BASE, 1: STEAM_NEW}, results=["systems away: SteamOS"],
         menu=Menu(BOTH, BOTH_MADE, chosen(STEAM_IS, "windows", STEAM_IS, away=True), ["hades", "boot0000 Windows"])),
    Case("menu, still gone: not said again", before=STEAM_KEPT, options={0: WINDOWS, 3: HADES},
         menu=Menu(chosen(STEAM_IS, "windows", STEAM_IS, away=True), made("hades", windows=0), None, ["hades", "boot0000 Windows"])),
    Case("menu, it is back", **AS_IT_IS, menu=Menu(chosen(STEAM_IS, "windows", STEAM_IS, away=True), made("hades", windows=0), BOTH, BOTH_SHOWN)),
    Case("menu, none of them is there: what is written stays for then", before=STEAM_KEPT, options={3: HADES}, seal="0003",
         results=["systems away: SteamOS"], menu=Menu(BOTH, BOTH_MADE, chosen(STEAM_IS, "windows", STEAM_IS, away=True))),
    Case("menu, the one by itself no longer allowed in the settings", {"noboot": STEAM_IS + "\n"}, before=STEAM_KEPT, allowed="",
         results=["noboot: done"], menu=Menu(BOTH, BOTH_MADE, chosen("hades", "windows"), ["hades", "boot0000 Windows"])),
    Case("menu, chosen in another computer: nothing changes", **AS_IT_IS, menu=Menu(BOTH, BOTH_MADE, pc="of another one")),
    Case("menu, a start that is not of UEFI: nothing changes", before=STEAM_KEPT, uefi=False, seal="", menu=Menu(BOTH, BOTH_MADE)),
    Case("menu, Live: nothing changes", **AS_IT_IS, menu=Menu(BOTH, BOTH_MADE, live=True)),
    Case("menu, a menu that is gone from the boot partition is made again", **AS_IT_IS, menu=Menu(BOTH, None, None, BOTH_SHOWN)),
    Case("menu, on the boot partition and not chosen: it goes", before="", menu=Menu("", BOTH_MADE, "", "none")),
    Case("menu, SteamOS did not start by itself: said once", **AS_IT_IS, results=["systems back: SteamOS"],
         menu=Menu(BOTH, "as made here", None, BOTH_SHOWN, note="hades_until=1800000000\nhades_times=xx\nhades_odd=\nhades_gave=back\n")),
    Case("menu, the clock of the computer does not go on", **AS_IT_IS, results=["systems clock: SteamOS"],
         menu=Menu(BOTH, "as made here", None, BOTH_SHOWN, note="hades_until=946684810\nhades_times=x\nhades_odd=\nhades_gave=clock\n")),
    Case("menu, SteamOS was asked for and started: nothing to say", **AS_IT_IS,
         menu=Menu(BOTH, "as made here", note="hades_until=1800000000\nhades_times=x\nhades_odd=\nhades_gave=\n")),
    Case("menu, every protection off: it stays as it is", before=STEAM_KEPT, seal="off", menu=Menu(BOTH, "as made here", off=True)),
    Case("menu, with Secure Boot and chosen before it: asked again, a no", before=STEAM_KEPT, sb=True, asked=["systems SteamOS, Windows 34701"],
         results=[NO_SYSTEMS], menu=Menu(BOTH, BOTH_MADE, "", "none")),
    Case("menu, the same, a yes and no key to sign it with", before=STEAM_KEPT, sb=True, yes=True, asked=["systems SteamOS, Windows 34701"],
         results=["systems on: failed (the boot partition could not keep it)"], menu=Menu(BOTH, BOTH_MADE, "", "none")),
    # the restarts, and the text
    Case("menu, a restart for the menus comes back past it", before=STEAM_KEPT, menus="changed", seal=None, next_=3,
         menu=Menu(BOTH, "as made here", back=True)),
    Case("menu, a restart into the system that was asked for", {"boot": allow(1, STEAM), "systems": "off\n"}, before=STEAM_KEPT, seal=None,
         next_=1, left=("systems",), menu=Menu(BOTH, "as made here")),
    Case("the boot menus as text", {"menutext": "on\n"}, results=["menutext on: done"], menu=Menu(text=True)),
    Case("the boot menus as text, not a request", {"menutext": "maybe\n"}, results=["menutext: not a request (taken as nothing)"]),
    Case("the boot menus as text, the boot partition cannot be written", {"menutext": "on\n"}, flash_fails=True,
         results=["menutext on: failed (the boot partition could not be written)"]),
]

# (an update that is about to be installed: hades_systems_leave)
UPDATES = ("menu, an update without it: the start menu of before", "menu, an update that has it: as it is",
           "menu, an update without it, and a start menu that was cut: as it is", "menu, an update without it, not written")

# (each must make the cases named fail; None: any)
MUTATIONS = [
    ("A1", "nobody is asked", '    if ! hades_confirm boot "$name"; then', "    if false; then", None),
    ("A2", "the restart of the init puts this system in place of the choice",
     '  [ -z "$HADES_BOOT_CHOSEN" ] || return 0\n  [ -d "$v" ]', '  [ -d "$v" ]',
     {c.name for c in CASES if c.next not in (None, 3) and not c.menu.kept}),
    ("A3", "an entry that changed goes to the seal", "      if (f[2] in kept) out", "      if (1) out", None),
    ("A4", "the name of an entry in a command", '    echo "$1" | hades_decision_keep $HADES_BOOT_ALLOWED',
     '    eval "echo \\"$1\\"" | hades_decision_keep $HADES_BOOT_ALLOWED', None),
    ("A5", "more than the seal takes", "hades_decision_lines $HADES_BOOT_ALLOWED | sed -n '/^[0-9a-f]\\{64\\} ./p' | tail -n 8",
     "hades_decision_lines $HADES_BOOT_ALLOWED | sed -n '/^[0-9a-f]\\{64\\} ./p'", {"as many as the seal takes"}),
    ("A6", "a link is read", '  hades_request_file "$d/boot" && req=', "  req=", {"a link in the place of the request"}),
    ("A7", "the variables are left writable", "        mount -o remount,ro $v\n", "", None),
    ("A8", "the record of before is not taken away", '    left=$(hades_boot_kept | while read -r s x; do\n      [ "$x" = "$name" ] && ! echo',
     "    left=$(hades_boot_kept | while read -r s x; do\n      false && ! echo",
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
    ("A16", "the menu is turned on and nobody is asked", '  if [ -n "$ask" ] && ! hades_confirm systems', '  if false && ! hades_confirm systems', None),
    ("A17", "a system that nobody allowed gets into the menu without a question", "      ask=yes new=yes\n", "      new=yes\n",
     {c.name for c in CASES if c.name.startswith("menu on already, one that nobody allowed")}),
    ("A18", "a system that is not allowed any more stays in the menu", ' && echo "$allowed" | grep -q "^$s "; then', "; then",
     {"menu, the one by itself no longer allowed in the settings"}),
    ("A19", "the menu is written at every start", "    if ! grep -qx \"# hades-mark: $mark\" $cfg 2>/dev/null ||", "    if true ||",
     {c.name for c in CASES if c.menu.was == "as made here" and c.menu.shows is None and c.next != 1}),
    ("A20", "the menu of another computer is changed in this one", '  if [ "$(echo "$kept" | sed -n \'s/^pc //p\')" != "$(hades_systems_pc)" ]; then',
     "  if false; then", {"menu, chosen in another computer: nothing changes"}),
    ("A21", "what is not there is said at every start", '    elif [ -z "$start" ] && [ -z "$here" ]; then', '    elif [ -z "$start" ]; then',
     {"menu, still gone: not said again"}),
    ("A22", "that a system did not start is said at every start", '    hades_flash_open hades_system /usr/bin/python3 -I $HADES_SYSTEMS_TOOL forget >/dev/null 2>&1\n', "",
     {"menu, SteamOS did not start by itself: said once", "menu, the clock of the computer does not go on"}),
    ("A23", "a restart of its own stops at the menu", "    hades_back\n    sync\n", "    sync\n", {"menu, a restart for the menus comes back past it"}),
    ("A24", "a restart into another system is passed by", '  [ -z "$HADES_BOOT_CHOSEN" ] && [ "$LIVE" != yes ] || return 0\n', "",
     {"menu, a restart into the system that was asked for"}),
    ("A25", "with Secure Boot, a menu that was not signed counts", "  if [ $rc = 3 ]; then\n", "  [ $rc != 3 ] || rc=0\n  if [ $rc = 3 ]; then\n",
     {c.name for c in CASES if c.menu.kept and c.sb}),
    ("A26", "a menu that could not be made is left chosen", "      if [ ! -f $cfg ]; then\n        hades_decision_drop $HADES_SYSTEMS\n", "      if false; then\n        :\n",
     {"menu on, a start menu that is not of Hades: off, and said", "menu on, a boot loader that does not know it"}),
    ("A27", "Windows is known by its number", 'set -- "$@" --windows "$win:$sum"', 'set -- "$@" --windows "$win:$(printf \'%064d\' 0)"', None),
    ("A28", "the words of the request are not looked at", '  case " hades ask $words " in *" $def "*) ;; *) def="" ;; esac\n', "",
     {"menu, not a request: a default that is not one of them"}),
    ("A29", "an update that has the menu takes it away", " && [ ! -f /update/usr/lib/libreelec/hades-systems-menu ] || return 0", " || return 0",
     {UPDATES[1]}),
    ("A30", "a start menu that was cut loses its entries", "          END { exit inside }' $b/grub.cfg >$b/grub.cfg.new && grep -q '^menuentry ' $b/grub.cfg.new && sync",
     "          END { exit 0 }' $b/grub.cfg >$b/grub.cfg.new && sync", {UPDATES[2]}),
    ("A31", "the space for films is not named to the seal", "&& writable=$films${writable:+,$writable}\n", "&& :\n",
     {c.name for c in CASES if c.films and c.films in c.writable}),
    ("A32", "one more than the seal takes", ' && [ "$(echo "$writable" | tr \',\' \'\\n\' | grep -c .)" -lt 16 ] && writable=',
     " && writable=", {"the space for films and 16 of the PC: those 16, as before"}),
    ("A14", "a request that stays", "  rm -f /sysroot/storage/.hades-requests/boot\n", "", None),
]

STAND_INS = r'''
LIVE=$LIVE_START FLASH_NETBOOT="" HADES_INSTALLER="" HADES_FIRST_START="" HADES_SEAL_SKIP="" HADES_SEAL_LINE="" HADES_SYS_UP=""
HADES_LINE=in_menus HADES_LINE_DEFAULT=yes HADES_ENTRY_HIDES=$ENTRY_HIDES HADES_RESET_DONE="" HADES_RESET_RESULT="" HADES_REQ_RESTART=""
HADES_RESTART_SAY="" HADES_MENUS_BEFORE=same HADES_LIVE_STORAGE=@/live HADES_SB_SLOT=/storage/slot HADES_SB_SLOT_DIR=/storage
HADES_DRIVE_FILE=""
mount() {
  echo "mount $*" >>@/mounts.log
  case "$*" in
    "-o remount,rw @/sysroot/flash") [ ! -e @/flash-fails ] && chmod 755 @/sysroot/flash @/sysroot/flash/EFI/BOOT ;;
    "-o remount,ro @/sysroot/flash") chmod 555 @/sysroot/flash @/sysroot/flash/EFI/BOOT ;;
    "-o remount,rw @/sysroot/sys/firmware/efi/efivars") sed -i 's| efivarfs ro| efivarfs rw|' @/mounts ;;
    "-o remount,ro @/sysroot/sys/firmware/efi/efivars") sed -i 's| efivarfs rw| efivarfs ro|' @/mounts ;;
    *) echo "mount: not expected: $*" >>@/unexpected; return 1 ;;
  esac
}
umount() { echo "$1" >>@/gone; }
sync() { :; }
usleep() { :; }
the_busybox() {
  case "$1" in
    mountpoint) case "$3" in @/*) ! grep -qxF "$3" @/gone 2>/dev/null ;; *) return 1 ;; esac ;;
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
  elif [ "$1 $2 $3" = "/usr/bin/python3 -I /usr/lib/libreelec/hades-systems-menu" ]; then
    shift 3
    echo "$1" >>@/tool
    /usr/bin/env -i HADES_FLASH=@/sysroot/flash HADES_MENU_PICTURE=/nonexistent @PYTHON@ -IB @TOOL@ "$@"
  elif [ "$1" = /usr/bin/sha256sum ]; then
    @IMAGE@ sha256sum
  elif [ "$*" = "/usr/sbin/blkid -o value -s UUID /dev/sdx2" ]; then
    echo @UUID@
  else
    echo "hades_system: not expected: $*" >>@/unexpected
    return 1
  fi
}
hades_confirm() {
  echo "$1${2:+ $2}${3:+ $3}" >>@/asked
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
hades_sb_key() { return 1; }
hades_tpm_end() { :; }
hades_drive_keep() { :; }
hades_drive_first() { :; }
hades_clean_start() { :; }
hades_autorun() { :; }
hades_writable_partitions() { echo "$OTHERS_MADE"; }
hades_films_partition() { echo "$FILMS_SPACE"; }
hades_key_copies() { :; }
hades_live_storage() { return 1; }
hades_menu_lang() { :; }
hades_screen_busy() { :; }
screen_lang() { echo en_gb; }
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
    text = text.replace('"/sysroot$HADES_SYSTEMS_TOOL"', '"@/sysroot$HADES_SYSTEMS_TOOL"')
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


PC = hashlib.md5(b"4c4c4544-0000\nBOARD-1\n").hexdigest()


def tool(flash, *args):
    """hades-systems-menu on that boot partition"""
    return subprocess.run([sys.executable, "-IB", MENU_TOOL, *args], env={"HADES_FLASH": str(flash), "HADES_MENU_PICTURE": "/nonexistent"},
                          capture_output=True, text=True, check=True).stdout.splitlines()


def under(folder):
    return {str(p.relative_to(folder)): p.read_bytes() for p in sorted(folder.rglob("*")) if p.is_file()}


def shown(flash):
    """the default and the systems of the menu of that boot partition; "none" without a menu"""
    text = flash / "EFI/BOOT/hades-systems/menu.cfg"
    if not text.exists():
        return "none"
    text = text.read_text()
    return re.findall(r"(?m)^# hades-systems: default=(\S+)$", text) + re.findall(r"(?m)^# hades-system: (.+)$", text)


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
    menu, boot = case.menu, flash / "EFI/BOOT"
    boot.mkdir(parents=True)
    (boot / "grub.cfg").write_bytes(menu.cfg)
    (boot / "bootx64.efi").write_bytes(menu.grub)
    for name, text in (("sys/class/dmi/id/product_uuid", "4c4c4544-0000\n"), ("sys/class/dmi/id/board_serial", "BOARD-1\n"),
                       ("sysroot/etc/os-release", 'NAME="x"\nBUILD_ID="one"\n'), ("sysroot/usr/lib/libreelec/hades-systems-menu", "")):
        (folder / name).parent.mkdir(parents=True, exist_ok=True)
        (folder / name).write_text(text)
    pc = "pc %s\n" % (hashlib.md5(menu.pc.encode()).hexdigest() if menu.pc else PC)
    if menu.kept:
        subprocess.run([VERITY, "put", flash, "hades-systems"], input=pc + menu.kept, text=True, check=True)
    if menu.off:
        subprocess.run([VERITY, "put", flash, "hades-protection"], input="level none\n", text=True, check=True)
    if menu.was == "as made here":
        # (the options in the order of the init, and its mark)
        w = made("0001", windows=0) + BOTH_MADE[9:]
        tool(flash, *w, "--mark", hashlib.md5(('BUILD_ID="one"\n' + " ".join(w) + "\n").encode()).hexdigest())
    elif menu.was:
        tool(flash, *menu.was)
    if menu.note:
        note = boot / "hades-systems/tries"
        note.write_bytes(("# GRUB Environment Block\n" + menu.note).encode().ljust(1024, b"#"))
    menu_before = under(boot)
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
    (folder / "proc/mounts").write_text("/dev/sdx1 %s vfat ro,noatime 0 0\n/dev/sdx2 %s ext4 rw 0 0\n" % (flash, folder / "sysroot/storage"))
    if case.flash_fails:
        (folder / "flash-fails").write_text("")
    (folder / "answer").write_text("0" if case.yes else "1")
    (folder / "menus").write_text(case.menus)
    (folder / "mounts").write_text("/dev/sdx1 /flash vfat ro 0 0\n/dev/sdx2 /storage ext4 rw 0 0\n"
                                   "efivarfs %s efivarfs ro 0 0\n" % variables)
    (folder / "hades-bootnext").write_text(script)
    text = (STAND_INS + functions + '\nhades_seal_prepare\necho "$HADES_SEAL_LINE" >@/line\n').replace(
        "@IMAGE@", str(IMAGE)).replace("@BIN@", str(WORK / "bin-image")).replace("@PYTHON@", sys.executable).replace(
        "@TOOL@", str(MENU_TOOL)).replace("@UUID@", STORAGE).replace("@/", str(folder) + "/")
    (folder / "start").write_text(text)
    boot.chmod(0o555)
    flash.chmod(0o555)
    if case.frozen:
        variables.chmod(0o555)
    try:
        done = subprocess.run([str(INITRAMFS), "sh", str(folder / "start")], cwd=folder,
                              env={"PATH": str(WORK / "bin-initramfs"), "LC_ALL": "C",
                                   "SECURE_BOOT": "yes" if case.sb else "no", "FILMS_SPACE": case.films, "OTHERS_MADE": case.others,
                                   "ENTRY_HIDES": "no" if case.others else "yes", "LIVE_START": "yes" if menu.live else "no", "SYSTEM_UP": "efivars" if case.uefi else ""},
                              stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=60)
    finally:
        mode = flash.stat().st_mode & boot.stat().st_mode & 0o777
        flash.chmod(0o755)
        boot.chmod(0o755)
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
    there = sorted(p.name for p in flash.iterdir() if p.name.startswith("hades-boot-allowed"))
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
    others = {p.name for p in flash.iterdir()} - set(there) - {"EFI", "hades-protection", "hades-protection.2", "hades-text"}
    text = subprocess.run([VERITY, "get", flash, "hades-systems"], capture_output=True, text=True).stdout if others else ""
    then = menu.kept if menu.then is None else menu.then
    if text != (pc + then if then else "") or others != ({"hades-systems", "hades-systems.2"} if then else set()):
        wrong.append("the menu that is kept: %r in %r" % (text, sorted(others)))
    after = under(boot)
    if menu.text:
        if (flash / "hades-text").exists() != menu.text:
            wrong.append("the boot menus are not text")
    if menu.was == "as made here" and menu.shows is None and "on" in lines(folder / "tool"):
        wrong.append("the menu is written again, and nothing changed")
    if menu.shows is None:
        if after != menu_before:
            wrong.append("the boot menus changed: %r" % sorted(k for k in after.keys() | menu_before.keys() if after.get(k) != menu_before.get(k)))
    elif shown(flash) != menu.shows:
        wrong.append("the menu of the systems: %r" % shown(flash))
    elif menu.shows == "none" and (after["grub.cfg"] != GRUB_CFG or set(after) != {"grub.cfg", "bootx64.efi"}):
        wrong.append("the start menu is not the one of before: %r" % sorted(after))
    elif menu.shows != "none" and (b"\n# hades-systems-begin\n" not in after["grub.cfg"] or b"hades_gave=" in after["hades-systems/tries"]):
        wrong.append("the start menu does not show the menu of the systems, or the note of GRUB is an old one")
    says = lines(folder / "dev/.hades_systems")
    if case.seal is not None and not menu.live and says[:1] != ["menu=" + ("on" if then and not menu.pc else "off")]:
        wrong.append("the settings read %r" % says)
    if (folder / "sysroot/storage/.hades-back").exists() != menu.back:
        wrong.append("the mark of a restart of this system is not as it should be")
    seal = None
    if not (folder / "rebooted").exists():
        line = (lines(folder / "line") or [""])[0]
        found = re.findall(r"(?:^| )bootnext=(\S*)", line)
        seal = found[0] if len(found) == 1 else "" if not found and line.startswith("flash=") else "bad line " + line
        writable = "".join(re.findall(r" writable=(\S*)$", line))
        if writable != case.writable:
            wrong.append("the seal lets these be written: %r" % writable)
        if line and seal and not re.fullmatch(r"[0-9A-F]{4}(,[0-9A-F]{4}){0,9}", seal):
            wrong.append("the kernel would not take the list of the seal")
        if lines(folder / "sys/kernel/security/hades/seal") != (["check " + line] if line else []):
            wrong.append("the line that the kernel checks is another one")
        seal = seal if line else "off"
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


def leave(which, source, where):
    """what is wrong when an update is about to be installed (hades_systems_leave), nothing when it is right"""
    folder = WORK / where / ("leave-%d" % which)
    flash = folder / "flash"
    boot = flash / "EFI/BOOT"
    for d in (boot, folder / "update/usr/lib/libreelec"):
        d.mkdir(parents=True)
    (boot / "grub.cfg").write_bytes(GRUB_CFG)
    (boot / "bootx64.efi").write_bytes(b"MZ bootentry unixtime")
    tool(flash, *BOTH_MADE)
    if which == 1:
        (folder / "update/usr/lib/libreelec/hades-systems-menu").write_text("")
    if which == 2:
        cut = (boot / "grub.cfg").read_bytes()
        (boot / "grub.cfg").write_bytes(cut.replace(b"# hades-systems-end\n", b""))
    before = under(boot)
    found = re.findall(r"^hades_systems_leave\(\) \{\n.*?^\}$", source, re.M | re.S)
    text = """disk=UUID=x
sync() { :; }
mount() {
  case "$*" in
    "-o remount,rw @/flash") [ -z "$FAILS" ] && chmod 755 @/flash/EFI/BOOT ;;
    "-o remount,ro @/flash") chmod 555 @/flash/EFI/BOOT ;;
    *) echo "mount: not expected: $*" >&2 ;;
  esac
}
""" + found[0].replace("=/flash/", "=@/flash/").replace("remount,rw /flash", "remount,rw @/flash").replace(
        "remount,ro /flash", "remount,ro @/flash").replace(" /update/", " @/update/") + "\nhades_systems_leave\n"
    (folder / "start").write_text(text.replace("@/", str(folder) + "/"))
    boot.chmod(0o555)
    done = subprocess.run([str(INITRAMFS), "sh", str(folder / "start")], cwd=folder, capture_output=True, text=True, timeout=60,
                          env={"PATH": str(WORK / "bin-initramfs"), "FAILS": "yes" if which == 3 else ""})
    mode = boot.stat().st_mode & 0o777
    boot.chmod(0o755)
    after, wrong = under(boot), []
    want = {"grub.cfg": GRUB_CFG, "bootx64.efi": b"MZ bootentry unixtime"} if which == 0 else before
    if after != want:
        wrong.append("the boot partition: %r" % sorted(k for k in after.keys() | want.keys() if after.get(k) != want.get(k)))
    if mode != 0o555:
        wrong.append("the boot partition is left writable")
    if done.returncode or done.stderr and which != 3:
        wrong.append("exit status %d: %s" % (done.returncode, done.stderr.strip()[:200]))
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

    def of_the_menu(name):
        return name.startswith(("menu", "the boot menus as text"))

    def leaves(text, where):
        return [(SimpleNamespace(name=name), leave(n, text, where)) for n, name in enumerate(UPDATES)]

    def every(text, where, cases):
        functions = extract(text)
        result = list(zip(cases, pool.map(lambda case: run(case, functions, script, where), cases)))
        result += leaves(text, where)
        shutil.rmtree(WORK / where, ignore_errors=True)
        return result

    for case, wrong in every(source, "init", CASES):
        failed += bool(wrong)
        print(("FAIL: %s: %s" % (case.name, "; ".join(wrong))) if wrong else "ok: " + case.name, flush=True)
    for name, what, old, new, expected in MUTATIONS:
        if source.count(old) != 1:
            print("FAIL: mutation %s (%s) does not apply: %d places" % (name, what, source.count(old)))
            failed += 1
            continue
        # (A1 to A15, A31 and A32 are of what goes to the seal, the others of the menu: each is seen by the cases of its part)
        part = [c for c in CASES if of_the_menu(c.name) == (15 < int(name[1:]) < 31)]
        caught = {case.name for case, wrong in every(source.replace(old, new), name, part) if wrong}
        good = caught == expected if expected else bool(caught)
        failed += not good
        print("%s: mutation %s caught (%s): %s" % ("ok" if good else "FAIL", name, what, "; ".join(sorted(caught))
                                                    or "nothing fails"), flush=True)
    shutil.rmtree(WORK, ignore_errors=True)
    print("ALL PASSED" if not failed else "%d FAILED" % failed)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
