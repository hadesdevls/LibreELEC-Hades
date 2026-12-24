#!/usr/bin/python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# The Secure Boot key of a computer that its TPM keeps, turned on and off and replaced (hades-sb-renew with hades-tpm): the
# computer of sb_renew_test.py (boot partition, slot, shim and MokManager), with a TPM of software that is started and measured
# at each start as firmware and shim do it (tpm_lab.py), and the firmware's list of what it measured. Turned on: a new key,
# which is never on the drive in the clear, not even for a moment, asked for at the firmware as any other; the first start that it signs is
# given it, as told beforehand. Turned off: the key in the clear again at once, or a new one where the TPM does not give
# it. What the firmware does not allow changed (dbx): the start goes on, and a new key takes its place. A TPM, or a list of
# the firmware, that does not serve: said, and nothing changed. A no at the firmware; a new key that is enrolled and that the TPM does not
# give; and a power cut before each write, and in the middle of each write of the slot: the computer starts, and what signs is
# there or can be asked for again.
#
# usage: tpm_renew_test.py SCRIPTS-OF-HADES-SECUREBOOT TESTVECTORS.CS HADES-TPM.C WORK [MUTATION...]
import hashlib
import io
import os
import re
import shutil
import struct
import subprocess
import sys
from contextlib import redirect_stdout

HERE = os.path.dirname(os.path.realpath(__file__))
SCRIPTS, VECTORS, TPM_C, WORK = sys.argv[1:5]
ONLY = sys.argv[5:]
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True
sys.argv = ["sb_renew_test.py", SCRIPTS, VECTORS, WORK]
import sb_renew_test as B
import tpm_lab

fails = []
oks = 0
PROG = os.path.join(WORK, "hades-tpm")
SHIM_GUID = bytes.fromhex("50ab5d6046e00043abb63dd810dd8b23")


def check(ok, what, more=""):
    global oks
    if ok:
        oks += 1
        print("ok ", what)
    else:
        fails.append(what)
        print("FAIL", what, str(more)[:700])
    sys.stdout.flush()


def variable(guid, name, value):
    """a UEFI_VARIABLE_DATA"""
    return guid + struct.pack("<QQ", len(name), len(value)) + name.encode("utf-16-le") + value


class Pc(B.Pc):
    """a computer with a TPM: `dbx`, the list of what its firmware does not allow"""

    def __init__(self, R, S, root, kernel, grub, k1pem, k1cert, extra=()):
        super().__init__(R, S, root, kernel, grub, k1pem, k1cert, extra)
        self.dbx = b"dbx of October"
        self.asked = 0         # (a start in which MokManager ran and was told to go on)
        self.has_log = True
        self.lie = b""         # (something measured that the list does not say)
        self.tpm = tpm_lab.Tpm(os.path.join(root, "tpm"))
        self.log = os.path.join(root, "measured")
        self.opened = os.path.join(root, "opened")
        self.spied = []
        self.between = None
        self.power()

    def power(self):
        """the firmware, shim and GRUB of this start: what they measure into PCR 7, and the list of it"""
        self.off()
        self.closed = False
        db = bytes.fromhex("cbb219d73a3d9645a3bcdad00e67656f")
        glob = bytes.fromhex("61dfe48bca93d211aa0d00e098032b8c")
        grub = self.S.Pe(open(os.path.join(self.flash, "EFI/BOOT/grubx64.efi"), "rb").read())
        by = [c for c in self.certs() if self.S.signed_with(grub, grub.signatures()[0][1], c) == "yes"]
        ev = [(0x80000001, variable(glob, "SecureBoot", b"\1")), (0x80000001, variable(glob, "PK", b"pk")),
              (0x80000001, variable(db, "db", b"db")), (0x80000001, variable(db, "dbx", self.dbx)), (4, b"\0\0\0\0"),
              (0x800000E0, variable(db, "db", b"the certificate of shim")),
              (0x800000E0, variable(SHIM_GUID, "SbatLevel", b"sbat,1,2024010900\n"))]
        if self.asked:
            ev.append((0x800000E0, variable(SHIM_GUID, "Shim", B.VENDOR)))
        ev += [(0x800000E0, variable(SHIM_GUID, "Shim", c)) for c in by[:1]]
        head = b"Spec ID Event03\0" + struct.pack("<IBBBBI", 0, 0, 2, 0, 2, 2) + struct.pack("<HHHH", 4, 20, 11, 32) + b"\0"
        log = struct.pack("<II20sI", 0, 3, b"", len(head)) + head
        for pcr, kind, data in [(0, 8, b"the firmware")] + [(7, k, d) for k, d in ev] + [(4, 0x80000003, b"what started")]:
            log += struct.pack("<III", pcr, kind, 2) + struct.pack("<H", 4) + hashlib.sha1(data).digest() + \
                struct.pack("<H", 11) + hashlib.sha256(data).digest() + struct.pack("<I", len(data)) + data
        if self.has_log:
            with open(self.log, "wb") as f:
                f.write(log)
        elif os.path.exists(self.log):
            os.unlink(self.log)
        self.tpm.start([(7, d) for _, d in ev] + ([(7, self.lie)] if self.lie else []))

    def off(self):
        if self.between:
            self.between.close()
            self.between = None
        self.tpm.stop(False)

    def boot(self, answer="yes", code=None):
        self.asked = answer == "none" and (self.get("MokNew") is not None or self.get("MokDel") is not None)
        ok = super().boot(answer, code)
        if ok:
            self.power()
        return ok

    def ask(self, *a, inp=b""):
        """hades-tpm, as the program that is tried runs it"""
        if self.closed:
            # (the kernel sends it nothing more in this start)
            why = b"closed: the TPM is closed in this start already"
            said = b"".join(b"%s not given %s\n" % (n, why) for n, at in ((b"first", 24), (b"second", 2048))
                            if open(self.slot, "rb").read()[at:].startswith(b"hades-tpm-key 1\n")) if a[0] == "open" else b""
            return subprocess.CompletedProcess(a, 1, said, b"" if said else b"hades-tpm: " + why + b"\n")
        if not self.between:
            self.between = tpm_lab.Between(self.tpm)
        fd = self.between.fd.fileno()
        return subprocess.run([PROG, *a], input=inp, capture_output=True, pass_fds=[fd], env={"HADES_TPM_FD": str(fd)})

    def kept(self):
        return b"hades-tpm-key 1\n" in open(self.slot, "rb").read()

    def run(self, request=None):
        """a start of the system, from what the init asks the TPM to the end of the init"""
        out = io.StringIO()
        argv = ["hades-sb-renew", "run", "--flash", self.flash, "--slot", self.slot, "--efivars", self.vars]
        if request:
            argv += ["--request", request]
            if len(request.split()) > 1:
                self.code = request.split()[1]
        self.open()
        if os.path.exists(self.said):
            argv += ["--said", self.said] + (["--open", self.opened] if os.path.exists(self.opened) else [])
        self.R.TPM_LOG = self.log
        real = self.R.subprocess.run
        # (the program that is tried runs /usr/bin/hades-tpm: here, that of this test, with the socket of its TPM)
        self.R.subprocess = type("P", (), {"PIPE": subprocess.PIPE, "run": staticmethod(
            lambda a, **k: self.ask(*a[1:], inp=k.get("input") or b"") if a[0] == "/usr/bin/hades-tpm" else real(a, **k))})
        try:
            with redirect_stdout(out):
                rc = self.R.main(argv)
        finally:
            self.R.subprocess = subprocess
        return rc, out.getvalue()

    @property
    def said(self):
        return self.opened + ".said"

    def open(self):
        for f in (self.opened, self.said):
            if os.path.exists(f):
                os.unlink(f)
        if self.kept():
            r = self.ask("open", self.slot, self.opened)
            with open(self.said, "wb") as f:
                f.write(r.stdout + r.stderr)

    def end(self):
        """the end of the init"""
        r = self.ask("close", self.slot).stdout.decode() if self.kept() else "drive\n"
        self.closed = True
        return r

    def signs(self):
        """whether the key of HADES-SB.CER can sign in this start, as the init finds it (hades_sb_key), and which it is"""
        self.open()
        at = self.opened if os.path.exists(self.opened) else self.slot
        want = self.S.cert_spki(self.S.load_cert(os.path.join(self.flash, "HADES-SB.CER")))
        for _, pem in self.S.pem_blocks(open(at, "rb").read()):
            if self.S.spki_or_none(pem) == want:
                return pem
        return None

    def on_drive(self, pem):
        """whether a piece of the key is in a file of the drive"""
        # (what is secret of it: the first seven lines have its public half, which is in the certificate too)
        body = [x for x in pem.split(b"\n") if len(x) == 64][7:]
        for d in (self.flash, os.path.dirname(self.slot)):
            for r, _, files in os.walk(d):
                for f in files:
                    b = open(os.path.join(r, f), "rb").read()
                    if any(x in b for x in body):
                        return os.path.join(r, f)
        return None


def scenario(R, S, name, k1, files, extra=()):
    return Pc(R, S, os.path.join(WORK, name), files[0], files[1], k1[0], k1[1], extra)


def cert_of(pc, name="HADES-SB.CER"):
    return pc.S.load_cert(os.path.join(pc.flash, name))


def whole(pc, request, answers=("yes", "yes")):
    """a request to its end; the text of each start"""
    if pc.closed:
        pc.boot("yes")
    seen = [pc.run(request)[1]]
    for a in answers:
        pc.end()
        if not pc.boot(a):
            seen.append("DOES NOT START")
            return seen
        seen.append(pc.run()[1])
    return seen


def settled(pc, tpm, k1cert, label, extra=()):
    """the end of a change: the computer starts, its key signs, and nothing is left of what changed it"""
    certs = pc.certs()
    cur = cert_of(pc)
    raw = open(pc.slot, "rb").read()
    pem = pc.signs()
    check(pc.starts() and pem is not None, label + ": the computer starts, and its key signs", pc.ask("open", pc.slot, pc.opened + "2").stdout)
    check(cur in certs and not any(pc.S.cert_spki(c) == pc.S.cert_spki(k1cert) for c in certs) and all(x in certs for x in extra),
          label + ": the key of before is not enrolled any more")
    check(pc.flash_files() == ["HADES-SB.CER"] and not os.path.lexists(pc.record) and pc.status()["phase"] is None,
          label + ": nothing is left of the renewal", pc.flash_files())
    check(pc.kept() == tpm and raw[2048:] == b"\n" * 2048 and (b"PRIVATE KEY" in raw) != tpm,
          label + (": the slot holds what the TPM keeps, and nothing in the clear" if tpm else ": the slot holds the key in the clear"))


def checks(R, S, quick):
    p = R.new_key()
    B.VENDOR = R.make_cert(p, 1600000000, mark=False)
    k1pem = R.new_key()
    k1 = (k1pem, R.make_cert(k1pem, 1800000000))
    z = R.make_cert(p, 1500000000, mark=False)
    files = (B.pe_file(40000, "kernel"), B.pe_file(20000, "grub"))
    extra = (R.esl(z),)

    # ---- turned on, used, replaced, turned off
    pc = scenario(R, S, "on", k1, files, extra)
    made = []
    real = R.new_key

    def new_key():
        made.append(real())
        return made[-1]
    R.new_key = new_key
    clear = []
    spies = []
    for owner, name in ((S, "write_checked"), (R, "slot_write"), (R.Efivars, "write"), (R, "record_write")):
        w = getattr(owner, name)
        spies.append((owner, name, w))

        def f(*a, w=w, name=name, **k):
            r = w(*a, **k)
            clear.extend((name, made.index(x), pc.on_drive(x)) for x in made if pc.on_drive(x))
            return r
        setattr(owner, name, f)
    try:
        t = pc.run("tpm 1234")[1]
        check("the firmware asks to enrol the new key" in t and "code 1234" in t and t.rstrip().endswith("restart"), "on: a new key is asked for at the firmware", t)
        check(pc.kept() and pc.signs() == k1pem, "on: until it is confirmed the key of before signs")
        said = pc.end()
        check(said == "", "on: and the TPM has nothing to say of the key of before", said)
        check(pc.boot("yes"), "on: the computer starts")
        t = pc.run()[1]
        check("the new key is in use" in t, "on: the TPM gives the new key in the start that signs with it", t)
        pc.end()
        check(pc.boot("yes"), "on: the computer starts with what the new key signed")
        t = pc.run()[1]
        check("renew: done" in t, "on: the old key is no longer enrolled", t)
        settled(pc, True, k1[1], "on", (z,))
        said = pc.end()
        check(said == "given\ntidied\n", "on: the PCR 7 of this start is the one that was told beforehand", said)
        k2 = cert_of(pc)
        check(R.mark_of(k2) == 2 and pc.S.spki_of_key(made[0]) == pc.S.cert_spki(k2), "on: the key is the one that was made")
        check(pc.boot("yes") and pc.signs() == made[0] and pc.end() == "given\n", "on: and so in the next start")
        check(not clear, "on: at no write is a new key on the drive in the clear", clear)
        check(not any(pc.on_drive(x) for x in [k1pem]), "on: nor is the key of before any more")
        t = pc.run("tpm 4321")[1]
        check("not done" in t and "is closed" in t and pc.get("MokNew") is None, "on: nor is one made where the TPM is closed", t)
        pc.boot("yes")
        t = pc.run("tpm 4321")[1]
        check("not done" in t and "keeps its key already" in t and pc.get("MokNew") is None, "on twice: nothing to do, and said", t)
        # what the firmware does not allow is another: as an update of Windows does
        pc.dbx = b"dbx of November"
        check(pc.boot("yes") and pc.signs() is None, "dbx: the TPM does not give the key, and the computer starts")
        t = pc.run()[1]
        check(t == "", "dbx: nothing is asked by itself", t)
        t = pc.run("cancel")[1]
        check("no renewal" in t, "dbx: nothing to cancel", t)
        said = pc.end()
        check(said.startswith("not given start: "), "dbx: the settings are told why", said)
        seen = whole(pc, "renew 2222")
        check("renew: done" in seen[-1], "dbx: a new key is asked for and takes its place", seen)
        settled(pc, True, k2, "dbx", (z,))
        check(pc.end().startswith("given"), "dbx: the TPM gives it")
        check(not clear, "dbx: no key is on the drive in the clear", clear)
    finally:
        for owner, name, w in spies:
            setattr(owner, name, w)
        R.new_key = real
    k3 = cert_of(pc)
    pc.boot("yes")
    pem3 = pc.signs()
    t = pc.run("plain 1111")[1]
    check("plain: done" in t and "restart" not in t and pc.get("MokNew") is None, "off: at once, and nothing is asked at the firmware", t)
    raw = open(pc.slot, "rb").read()
    check(raw == R.SLOT_MAGIC + pem3 + b"\n" * (4096 - 24 - len(pem3)) and cert_of(pc) == k3, "off: the slot is as an installer writes it, with the same key")
    check(pc.boot("yes") and pc.run()[1] == "" and pc.end() == "drive\n", "off: the next start asks nothing of the TPM")
    t = pc.run("plain 1111")[1]
    check("plain: not done" in t and open(pc.slot, "rb").read() == raw, "off twice: nothing to do, and said", t)

    # ---- off, where the TPM does not give the key: a new one, in the clear
    pc = scenario(R, S, "off", k1, files, extra)
    whole(pc, "tpm 1234")
    pc.end()
    k2 = cert_of(pc)
    pc.dbx = b"dbx of November"
    pc.boot("yes")
    seen = whole(pc, "plain 3333")
    check("asks to enrol" in seen[0] and "renew: done" in seen[-1], "off, not given: a new key takes its place", seen)
    settled(pc, False, k2, "off, not given", (z,))

    # ---- a no at the firmware, and what it changes in that start
    for on in (False, True):
        label = "no, replaced" if on else "no"
        pc = scenario(R, S, "no", k1, files)
        if on:
            whole(pc, "tpm 1234")
            pc.end()
            pc.dbx = b"dbx of November"
            pc.boot("yes")
        before = open(pc.slot, "rb").read()
        pc.run("renew 1234" if on else "tpm 1234")
        pc.end()
        check(pc.boot("none"), label + ": the computer starts")
        t = pc.run()[1]
        check("was not enrolled" in t, label + ": said", t)
        t = pc.run("retry 7654")[1]
        check("retry: the firmware asks" in t, label + ": asked again", t)
        pc.boot("none")
        t = pc.run("cancel")[1]
        check("cancel: done" in t and open(pc.slot, "rb").read() == before and pc.flash_files() == ["HADES-SB.CER"], label + ": given up, all as before", t)
        t = pc.run("tpm 0001" if not on else "renew 0001")[1]
        check("asks to enrol" in t, label + ": and it can be asked for again", t)

    # ---- the new key is enrolled, and that start is not one that it was kept for
    pc = scenario(R, S, "between", k1, files)
    pc.run("tpm 1234")
    pc.dbx = b"dbx of November"
    pc.boot("yes")
    t = pc.run()[1]
    check("given up" in t and "does not give the new key" in t, "changed in between: the new key is given up, and said", t)
    check(pc.signs() == k1pem and pc.starts() and not pc.kept() and pc.flash_files() == ["HADES-SB.CER"], "changed in between: the computer is as before")
    # (a TPM that does not answer in that start: it may in the next one)
    pc = scenario(R, S, "waits", k1, files)
    pc.run("tpm 1234")
    pc.boot("yes")
    pc.end()
    t = pc.run()[1]
    check("renew: waiting" in t and pc.kept() and pc.signs() == k1pem, "the TPM closed in that start: the renewal waits", t)
    pc.boot("yes")
    for verb in ("plain 1234", "tpm 1234"):
        t = pc.run(verb)[1]
        check("not done (a renewal of the key is under way)" in t and pc.signs() == k1pem and pc.status()["phase"] == "new",
              "asked for during a renewal (%s): said, and it goes on" % verb.split()[0], t)
    t = pc.run("cancel")[1]
    check("cancel: not done (the new key is enrolled already" in t and "the new key is in use" in t, "and goes on in the next one, also where it is to be given up", t)

    # ---- where it cannot be kept, nothing is changed
    def refused(name, change, why):
        pc = scenario(R, S, name, k1, files)
        change(pc)
        pc.power()
        before = open(pc.slot, "rb").read()
        t = pc.run("tpm 1234")[1]
        check("not done: " in t and why in t and open(pc.slot, "rb").read() == before and pc.flash_files() == ["HADES-SB.CER"] and
              pc.get("MokNew") is None and "restart" not in t, name + ": said, and nothing is changed", t)
        pc.off()

    def attr(**k):
        return lambda pc: pc.__dict__.update(k)
    refused("no list of the firmware", attr(has_log=False), "gives no list of what it measures")
    refused("a list that is not what the TPM has", attr(lie=b"not said"), "is not what its TPM has")

    def owned(pc):
        pc.tpm.password(tpm_lab.OWNER, b"nobody knows it")
    refused("a TPM with an owner and no root key", owned, "the TPM of this computer: ")
    if quick:
        pc.off()
        return
    # ---- a power cut before each write, and in the middle of each write of the slot
    for name, plan in (("on", ["tpm 1234"]), ("replaced", ["tpm 1234", None, None, "renew 1234"]), ("off", ["tpm 1234", None, None, "plain 1234"])):
        bad = []
        pc = scenario(R, S, "count", k1, files, extra)
        first = cuts_from(pc, plan)
        c = B.Counter(R, S)
        slot, wrapped = [], R.slot_write

        def count(*a, **k):
            slot.append(c.n + 1)
            return wrapped(*a, **k)
        R.slot_write = count
        whole(pc, plan[-1]) if name != "off" else pc.run(plan[-1])
        c.undo()
        pc.off()
        for n in range(1, c.n + 1):
            for torn in (None, 0b0011, 0b1100, 0b0101, 0b1010) if n in slot else (None,):
                why = cut_run(R, S, scenario(R, S, "cut", k1, files, extra), plan, n, torn, z)
                if why:
                    bad.append("%s %s: %s" % (n, torn, why))
        check(c.n > 2 and slot and not bad, "power cuts, %s: before each of the %d writes, and in the middle of the %d of the slot" % (name, c.n, len(slot)), bad[:4])


def cuts_from(pc, plan):
    """to the start in which the last request of the plan is made"""
    if len(plan) > 1:
        whole(pc, plan[0])
        pc.end()
        if plan[-1].startswith("renew"):
            pc.dbx = b"dbx of November"
        pc.boot("yes")


def cut_run(R, S, pc, plan, n, torn, z):
    """the last request of the plan with a power cut at the n-th write (torn: which quarters of a write of the slot reach the
    drive); then starts until it ends, asked again where it was lost. '' or what went wrong"""
    try:
        cuts_from(pc, plan)
        k1cert = cert_of(pc)
        c = B.Counter(R, S, n)
        if torn is not None:
            real = R.slot_write
            slot_write = [w for o, name, w in c.saved if name == "slot_write"][0]

            def f(path, at, data):
                if c.n + 1 != n:
                    return real(path, at, data)
                raw = bytearray(open(path, "rb").read())
                base = at // 2048 * 2048
                for q in range(4):
                    if torn >> q & 1:
                        a, b = max(at, base + 512 * q), min(at + len(data), base + 512 * q + 512)
                        raw[a:b] = data[a - at:b - at]
                with open(path, "r+b") as fo:
                    fo.write(raw)
                c.n += 1
                raise B.Cut()
            R.slot_write = f
        request = plan[-1]
        try:
            for i in range(3):
                pc.run(request if i == 0 else None)
                pc.end()
                if not pc.boot("yes"):
                    return "does not start"
        except B.Cut:
            pass
        finally:
            if torn is not None:
                R.slot_write = slot_write
            c.undo()
        want_tpm = not request.startswith("plain")
        for _ in range(7):
            if not pc.starts():
                return "the computer does not start after the cut"
            if not pc.boot("yes"):
                return "a start after the cut is refused"
            t = pc.run()[1]
            signs = pc.signs() is not None
            pc.end()
            if pc.status()["phase"] is None and not os.path.lexists(pc.record):
                if pc.kept() == want_tpm and signs and b"-----" not in open(pc.slot, "rb").read()[2048:]:
                    break
                # (lost with the cut: asked for again, as the settings do)
                pc.boot("yes")
                t = pc.run(request)[1]
                pc.end()
            elif "was not enrolled" in t or "still enrolled" in t:
                pc.boot("yes")
                pc.run("retry 1234")
                pc.end()
        else:
            return "it does not end: phase %s, kept %s, signs %s: %s" % (pc.status()["phase"], pc.kept(), signs, t[-300:])
        if z not in pc.certs() or not pc.starts() or pc.flash_files() != ["HADES-SB.CER"]:
            return "what is left: %s" % pc.flash_files()
        return ""
    finally:
        pc.off()


# (name, the program, what is there, what is put in its place)
MUTANTS = [
    ("N1", "renew", "data2 = tpm_keep(pem2, S.cert_spki(cert2), cur, cert2) if tpm else pem2", "data2 = pem2"),
    ("N2", "renew", "    first = lines_after(new[0].data, SECOND - FIRST)", "    first = lines_after(pem2, SECOND - FIRST)"),
    ("N3", "renew", "data[32:-len(cert1)] + cert2", "data[32:]"),
    ("N4", "renew", "    if was.hex() != now:", "    if False:"),
    ("N5", "renew", "    if not changed:", "    if changed:"),
    ("N6", "renew", "            if code2 in (\"start\", \"other\", \"damaged\", \"unfit\"):", "            if True:"),
    ("N7", "renew", "            if code2 in (\"start\", \"other\", \"damaged\", \"unfit\"):", "            if False:"),
    ("N8", "renew", "        tpm = first.kept\n", "        tpm = False\n"),
    ("N9", "renew", "        step1(box, out, code, certs, False)", "        step1(box, out, code, certs)"),
    ("N10", "renew", "    slot_write(box.slot, SECOND, lines_after(have[0], SLOT_SIZE - SECOND))\n", ""),
    ("N11", "renew", "            if enrolled and any(p.pem is not None for p in new):", "            if False:"),
    ("N12", "renew", " and first.pem is not None and tpm == first.kept:", ":"),
    ("N13", "renew", "    if verb in (\"tpm\", \"plain\"):\n", "    if False:\n"),
    ("N14", "tpm", "(!S->two || wrap_make(", "(1 || wrap_make("),
]
# (that only the power cuts catch)
FULL = ("N10",)


def build(text, out):
    c = out + ".c"
    with open(c, "w", encoding="utf-8") as f:
        f.write(text)
    r = subprocess.run(["gcc", "-O1", "-Wall", "-Wextra", "-DHADES_TEST", "-DLIMIT_OPEN=5", "-DLIMIT_SEAL=5", "-DLIMIT_CLOSE=5", "-I",
                        os.path.dirname(os.path.realpath(TPM_C)), "-o", out, c], capture_output=True, text=True)
    return r.returncode == 0


def main():
    global PROG, fails, oks
    os.makedirs(WORK, exist_ok=True)
    renew = open(os.path.join(SCRIPTS, "hades-sb-renew"), encoding="utf-8").read()
    sign = open(os.path.join(SCRIPTS, "hades-sb-sign"), encoding="utf-8").read()
    tpm = open(TPM_C, encoding="utf-8").read()
    check(build(tpm, PROG), "it compiles")
    if not ONLY:
        R, S = B.setup(renew, sign, os.path.join(WORK, "prog"))
        checks(R, S, False)
    good, bad = oks, list(fails)
    out = sys.stdout
    for name, where, old, new in MUTANTS:
        if ONLY and name not in ONLY:
            continue
        src = renew if where == "renew" else tpm
        if src.count(old) != 1:
            print("MUTATION", name, "does not apply")
            bad.append(name)
            continue
        if where == "tpm":
            PROG = os.path.join(WORK, "hades-tpm.mutant")
            if not build(src.replace(old, new), PROG):
                print("MUTATION", name, "does not compile")
                bad.append(name)
                continue
        R, S = B.setup(src.replace(old, new) if where == "renew" else renew, sign, os.path.join(WORK, "mut"))
        fails, oks = [], 0
        why = ""
        with open(os.path.join(WORK, "mutant.log"), "w") as log:
            sys.stdout = log
            try:
                checks(R, S, name not in FULL)
            except Exception as e:  # (a mutation may break the program outright)
                why = "%s: %s" % (type(e).__name__, e)
            finally:
                sys.stdout = out
        PROG = os.path.join(WORK, "hades-tpm")
        if fails or why:
            print("mutation %s caught: %s" % (name, fails[0] if fails else why))
        else:
            print("MUTATION", name, "was not caught")
            bad.append(name)
        sys.stdout.flush()
    subprocess.run(["pkill", "-KILL", "-f", "tpmstate dir=" + WORK + "/"], check=False)
    print("ALL PASSED: %d checks" % good if not bad else "FAILED: %d: %s" % (len(bad), "; ".join(bad)[:800]))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
