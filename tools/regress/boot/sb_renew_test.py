#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""sb_renew_test.py <scripts folder of hades-secureboot> <TestVectors.cs of tools/hades-installer> <work folder>

A new Secure Boot key for a computer whose key was made before 2.0 (hades-sb-renew) and the signer it uses
(hades-sb-sign), on the host, with a stand-in for the firmware: shim and MokManager as shim 16.1 does it (MokManager.c: a
request is used once, whatever the answer, and only with its password; MokDel takes every certificate of MokList whose
bytes are those of one of MokDel, whatever its owner; shim's copy MokListRT made again at each start, its vendor
certificate first, in two parts), and a start that is refused where GRUB or the kernel is not signed once, with a
certificate of MokList.
  - the signer: the key of the certificate taken from a slot with two keys; a key torn from two keys, which openssl
    reads with the public key of the first, not taken for it; strip keeps the Authenticode hash; resign gives the bytes
    that sign gives on the file before it was signed; a file signed with neither key is refused and left as it is; one
    signature, never two;
  - the certificate: the installer's fields, the mark last, 2 read back, none on a certificate without it; byte for byte
    the installer's (SbCert.Make) on its test key, with the mark and without (its SHA-256 vectors);
  - the renewal: enrolled, used, the old key deleted (each copy and each certificate of it, of any owner, and nothing
    else); the enrolment refused, then given up (cancel) or asked again (retry); cancel once the new key is enrolled is
    not done and said; the deletion refused, then kept (keep) and asked again, never while GRUB or the kernel is signed
    with the old key; once it is deleted, the kernel signed with it does not start; a key of 2.0 is not renewed, and a
    renewed key is not offered again; a MokListRT that is not shim's copy; a variable that the firmware does not take
    (all undone, the password before its request); the files of a renewal gone (the installer for Windows writes a boot
    partition of its own): taken up again where the new key is enrolled, begun again where it is not; once the old key
    is to be deleted (phase old, kept), put back from the record in the storage, which a removal by the system or a
    hard reset makes again; a record that does not check is removed and never taken (one made up without the key, one
    of another computer), one that cannot be checked (no slot in that start) is left as it is, and a computer without
    Secure Boot removes it and says nothing; the old key is never asked to be deleted where it is the key in use;
  - (3.0) a key of LibreELEC Hades taken away from the computer (forget): the settings see each enrolled one, by its name,
    and which is that of the drive; one is asked to be deleted, with its code, and nothing changes on the drive; a no
    leaves it, a yes deletes it alone; one that is not of LibreELEC Hades, or while a renewal is under way: never;
  - a power cut before each write of the whole renewal, and in the middle of a write of the slot: the computer starts at
    that moment and at each start after, and the renewal ends with the new key alone or the old key as before.
Each of the mutations of the programs (MUTANTS, SIGN_MUTANTS) must fail a check. The last line: ALL PASSED, or N FAILED."""
import calendar
import hashlib
import importlib.machinery
import importlib.util
import io
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import time
import uuid
from contextlib import redirect_stdout

SCRIPTS, VECTORS, WORK = sys.argv[1], sys.argv[2], sys.argv[3]
sys.dont_write_bytecode = True
SHIM = "605dab50-e046-4300-abb6-3dd810dd8b23"
OTHER_OWNER = uuid.UUID("77fa9abd-0359-4d32-bd60-28f4e78f784b").bytes_le
FAILS = []


def ok(cond, what):
    print(("ok: " if cond else "FAIL: ") + what)
    if not cond:
        FAILS.append(what)
    return cond


def load(name, path):
    loader = importlib.machinery.SourceFileLoader(name, path)
    spec = importlib.util.spec_from_loader(name, loader)
    mod = importlib.util.module_from_spec(spec)
    loader.exec_module(mod)
    return mod

# ---- a computer: boot partition, slot, EFI variables, and the firmware


class Cut(Exception):
    pass


class Pc:
    def __init__(self, R, S, root, kernel, grub, k1pem, k1cert, extra_mok=()):
        self.R, self.S = R, S
        shutil.rmtree(root, ignore_errors=True)
        self.root = root
        self.flash = os.path.join(root, "flash")
        self.vars = os.path.join(root, "efivars")
        self.slot = os.path.join(root, "storage", ".hades-secureboot", "key")
        self.record = os.path.join(os.path.dirname(self.slot), "renew")
        for d in (os.path.join(self.flash, "EFI", "BOOT"), self.vars, os.path.dirname(self.slot)):
            os.makedirs(d)
        sign = lambda data: S.sign_checked(S.Pe(data), k1cert, k1pem, "261215120000Z")
        open(os.path.join(self.flash, "KERNEL"), "wb").write(sign(kernel))
        open(os.path.join(self.flash, "EFI/BOOT/grubx64.efi"), "wb").write(sign(grub))
        open(os.path.join(self.flash, "HADES-SB.CER"), "wb").write(k1cert)
        slot = b"hades-secureboot-slot 1\n" + k1pem
        open(self.slot, "wb").write(slot + b"\n" * (4096 - len(slot)))
        # MokList, kept by the firmware (non-volatile, not seen by the system)
        self.moklist = R.esl(k1cert) + b"".join(extra_mok)
        self.vendor = R.esl(VENDOR)
        self.code = None
        self.mirror()

    def var(self, name):
        return os.path.join(self.vars, name + "-" + SHIM)

    def get(self, name):
        try:
            return open(self.var(name), "rb").read()[4:]
        except FileNotFoundError:
            return None

    def drop(self, name):
        try:
            os.unlink(self.var(name))
        except FileNotFoundError:
            pass

    def mirror(self):
        for f in os.listdir(self.vars):
            if f.startswith("MokListRT"):
                os.unlink(os.path.join(self.vars, f))
        data = self.vendor + self.moklist
        # (split as shim does when it does not fit: here at a list's end, in two parts)
        cut = len(self.vendor)
        open(self.var("MokListRT"), "wb").write(struct.pack("<I", 6) + data[:cut])
        open(self.var("MokListRT1"), "wb").write(struct.pack("<I", 6) + data[cut:])

    def certs(self):
        return self.R.esl_certs(self.moklist)

    def starts(self):
        """whether shim starts GRUB and GRUB the kernel: each signed once, with a certificate of MokList"""
        for f in ("EFI/BOOT/grubx64.efi", "KERNEL"):
            pe = self.S.Pe(open(os.path.join(self.flash, f), "rb").read())
            sigs = pe.signatures()
            if len(sigs) != 1 or not any(self.S.signed_with(pe, sigs[0][1], c) == "yes" for c in self.certs()):
                return False
        return True

    def boot(self, answer="yes", code=None):
        """a start through shim: MokManager where a request waits (answer yes, no, or none: "Continue boot"), then
        MokListRT; False where the firmware would not start GRUB or the kernel"""
        new, auth = self.get("MokNew"), self.get("MokAuth")
        dele, dauth = self.get("MokDel"), self.get("MokDelAuth")
        self.drop("MokTimeout")
        for n in ("MokNew", "MokDel"):
            self.drop(n)
        # (a password that is not the one of the request, or none: MokManager does not change MokList)
        pw = (code or self.code or "").encode("utf-16-le")
        if new is not None and answer == "yes" and auth == hashlib.sha256(new + pw).digest():
            self.moklist += new
        if dele is not None and answer == "yes" and dauth == hashlib.sha256(dele + pw).digest():
            gone = self.R.esl_certs(dele)
            keep, at = b"", 0
            while at < len(self.moklist):
                size = struct.unpack_from("<I", self.moklist, at + 16)[0]
                one = self.moklist[at:at + size]
                if self.R.esl_certs(one)[0] not in gone:
                    keep += one
                at += size
            self.moklist = keep
        for n in ("MokAuth", "MokDelAuth"):
            self.drop(n)
        self.mirror()
        return self.starts()

    def run(self, request=None):
        out = io.StringIO()
        argv = ["hades-sb-renew", "run", "--flash", self.flash, "--slot", self.slot, "--efivars", self.vars]
        if request:
            argv += ["--request", request]
        if request and request.split()[0] in ("renew", "retry", "forget"):
            self.code = request.split()[1]
        with redirect_stdout(out):
            rc = self.R.main(argv)
        return rc, out.getvalue()

    def status(self):
        out = io.StringIO()
        with redirect_stdout(out):
            self.R.main(["hades-sb-renew", "status", "--flash", self.flash, "--slot", "/nonexistent",
                         "--efivars", self.vars])
        return json.loads(out.getvalue())

    def flash_files(self):
        return sorted(f for f in os.listdir(self.flash) if f.startswith(("HADES-SB", "hades-sb")))

    def slot_keys(self):
        return self.S.pem_blocks(open(self.slot, "rb").read())


def pe_file(size, seed):
    """a PE32+ file as the signer reads it: headers, one section, and `size` bytes of data"""
    data = bytearray(size)
    data[0:2] = b"MZ"
    struct.pack_into("<I", data, 0x3C, 0x80)
    data[0x80:0x84] = b"PE\0\0"
    struct.pack_into("<HH", data, 0x84, 0x8664, 1)
    struct.pack_into("<H", data, 0x94, 240)
    opt = 0x98
    struct.pack_into("<H", data, opt, 0x20B)
    struct.pack_into("<I", data, opt + 60, 0x200)
    struct.pack_into("<I", data, opt + 108, 16)
    sec = opt + 240
    struct.pack_into("<II", data, sec + 16, size - 0x200, 0x200)
    rnd = hashlib.sha256(seed.encode()).digest()
    for i in range(0x200, size, 32):
        data[i:i + 32] = rnd[:min(32, size - i)]
    return bytes(data)


def final_ok(pc, k1, k2cert, others, label):
    certs = pc.certs()
    spki = pc.S.cert_spki
    ok(not any(spki(c) == spki(k1) for c in certs), label + ": no certificate of the old key is enrolled")
    ok(k2cert in certs, label + ": the new certificate is enrolled")
    ok(all(o in certs for o in others), label + ": the other certificates of MokList are kept")
    ok(open(os.path.join(pc.flash, "HADES-SB.CER"), "rb").read() == k2cert and pc.flash_files() == ["HADES-SB.CER"] and
       not os.path.lexists(pc.record),
       label + ": the boot partition has the new certificate alone, and no state of the renewal (nor its record)")
    keys = pc.slot_keys()
    raw = open(pc.slot, "rb").read()
    ok(len(keys) == 1 and keys[0][0] == 24 and pc.R.S.spki_of_key(keys[0][1]) == spki(k2cert) and
       raw == pc.R.SLOT_MAGIC + keys[0][1] + b"\n" * (4096 - 24 - len(keys[0][1])),
       label + ": the slot holds the new key alone, where the installer puts it, and line ends after it")
    st = pc.status()
    ok(st["mark"] == 2 and st["offer"] is False and st["phase"] is None, label + ": the new key has the mark: no new offer")
    ok(pc.starts(), label + ": the computer starts (GRUB and the kernel signed once, with the new key)")


def renew_all(pc, k1, code="1234", answers=("yes", "yes")):
    """renew, the firmware's two questions answered; [(rc, text)] of each run"""
    seen = [pc.run("renew " + code)]
    ok(pc.boot(answers[0]), "renew: the computer starts after the enrolment question")
    seen.append(pc.run())
    ok(pc.boot(answers[1]), "renew: the computer starts after the deletion question")
    seen.append(pc.run())
    return seen


def renew_rest(pc, done=0):
    """the renewal to its end, from where it is: each start answered yes"""
    for _ in range(4 - done):
        pc.run()
        if pc.status()["phase"] is None:
            return
        pc.boot("yes")


def scenario(R, S, name, k1pem, k1cert, kernel, grub, extra=()):
    return Pc(R, S, os.path.join(WORK, name), kernel, grub, k1pem, k1cert, extra)


def checks(R, S, quick=False):
    global VENDOR
    k1pem = R.new_key()
    k1cert = R.make_cert(k1pem, 1700000000, mark=False)
    VENDOR = R.make_cert(R.new_key(), 1600000000, mark=False)
    kernel, grub = pe_file(0x40000, "kernel"), pe_file(0x10000 + 3, "grub")
    # ---- the signer
    if not quick:
        k2pem = R.new_key()
        k2cert = R.make_cert(k2pem, 1800000000)
        two = os.path.join(WORK, "two-keys")
        open(two, "wb").write(b"hades-secureboot-slot 1\n" + k1pem + b"\n" * 300 + k2pem + b"\n" * 10)
        c2 = os.path.join(WORK, "k2.der")
        open(c2, "wb").write(k2cert)
        ok(S.key_of_cert(two, k2cert) == k2pem and S.key_of_cert(two, k1cert) == k1pem,
           "signer: the key of each certificate is taken from a slot with two keys")
        plain = S.Pe(kernel)
        a = S.sign_checked(plain, k1cert, k1pem, "261215120000Z")
        b = S.sign_checked(S.Pe(S.Pe(a).unsigned_bytes()), k2cert, k2pem, "261215120000Z")
        ok(b == S.sign_checked(plain, k2cert, k2pem, "261215120000Z"),
           "signer: signed again, the bytes of a signature made on the file before it was signed")
        ok(S.Pe(S.Pe(a).unsigned_bytes()).digest() == S.Pe(a).digest() == plain.digest(),
           "signer: without its signature, the same Authenticode hash")
        f = os.path.join(WORK, "f.efi")
        open(f, "wb").write(S.sign_checked(S.Pe(grub), VENDOR_PAIR[1], VENDOR_PAIR[0], "261215120000Z"))
        before = open(f, "rb").read()
        c1 = os.path.join(WORK, "k1.der")
        open(c1, "wb").write(k1cert)
        rc = S.main(["s", "resign", "--key", two, "--cert", c2, "--old-cert", c1, "--in", f, "--out", f])
        ok(rc == 1 and open(f, "rb").read() == before, "signer: a file signed with neither key is refused and kept")
        open(f, "wb").write(a)
        with redirect_stdout(io.StringIO()):
            rc = S.main(["s", "resign", "--key", two, "--cert", c2, "--old-cert", c1, "--in", f, "--out", f])
        pe = S.Pe(open(f, "rb").read())
        ok(rc == 0 and len(pe.signatures()) == 1 and S.signed_with(pe, pe.signatures()[0][1], k2cert) == "yes",
           "signer: resign leaves one signature, with the new key")
        # a key torn from two (the beginning of one, the end of another, as a write cut in the middle leaves it) that
        # openssl reads, with the public key of the first: never taken for that key
        mixed = None
        for _ in range(40):
            a, b = R.new_key(), R.new_key()
            try:
                if S.spki_of_key(a[:1000] + b[1000:]) == S.spki_of_key(a):
                    mixed = a[:1000] + b[1000:]
                    break
            except RuntimeError:
                pass
        ok(mixed is not None, "signer: a key torn from two that openssl reads with the public key of the first (made)")
        if mixed:
            torn = os.path.join(WORK, "torn-keys")
            body = b"hades-secureboot-slot 1\n" + mixed + b"\n" * (2048 - 24 - len(mixed)) + a
            open(torn, "wb").write(body + b"\n" * (4096 - len(body)))
            ok(S.spki_or_none(mixed) is None and S.key_of_cert(torn, R.make_cert(a, 1800000000)) == a,
               "signer: such a key is not a key; the whole one, after it, is taken")
        rc = S.main(["s", "strip", "--in", f, "--out", f + ".plain"])
        ok(rc == 0 and S.Pe(open(f + ".plain", "rb").read()).cert_table_size == 0 and
           S.Pe(open(f + ".plain", "rb").read()).digest() == plain.digest(), "signer: strip, the same hash and no table")
        # ---- the certificate
        text = subprocess.run(["openssl", "x509", "-inform", "DER", "-noout", "-subject", "-enddate", "-ext",
                               "basicConstraints,keyUsage,extendedKeyUsage"], input=k2cert, capture_output=True).stdout
        spki = S.cert_spki(k2cert)
        ok(b"subject=CN=LibreELEC Hades Secure Boot 2027-01-15 " + R.short_name(spki).encode() in text and
           b"notAfter=Dec 31 23:59:59 9999 GMT" in text and b"CA:FALSE" in text and b"Digital Signature" in text and
           b"Code Signing" in text, "certificate: the fields of the installer's")
        ok(k2cert.find(R.MARK2) == len(k2cert) - 15 - 261 - len(R.MARK2) and R.mark_of(k2cert) == 2 and
           R.mark_of(k1cert) == 0, "certificate: the mark is the last extension, read back as 2; none without it")
        # the vectors of the installer for Windows (tools/hades-installer: TestVectors.cs, its test key; DriveTests.cs,
        # the SHA-256 of SbCert.Make(that key, 2026-11-18 00:00:00 UTC, a serial of 16 zeros), with the mark and without)
        src = open(VECTORS, encoding="utf-8").read()
        tk = re.search(r'TestKeyPem = "([^"]+)"', src).group(1).replace("\\n", "\n").encode("ascii")
        when = calendar.timegm((2026, 11, 18, 0, 0, 0))
        marked, plain = R.make_cert(tk, when, bytes(16)), R.make_cert(tk, when, bytes(16), mark=False)
        ok(len(marked) == 884 and hashlib.sha256(marked).hexdigest() ==
           "5031605e347524fd6f3a241cf7f5801142a81a8e8cd0e79655e76662fc850744" and len(plain) == 856 and
           hashlib.sha256(plain).hexdigest() == "5d401e102c198b5b73c45121a182add79d431319888ae04373d37a290035e9bf",
           "certificate: byte for byte the installer's, with the mark and without (its test key and vectors)")
        ok(R.mark_of(marked) == 2 and R.mark_of(plain) == 0, "certificate: the installer's without the mark is an older key")
    # ---- the renewal, accepted (old key twice in MokList, one of another owner, and a second certificate of it)
    k1again = R.make_cert(k1pem, 1700000500, mark=False)
    z = R.make_cert(R.new_key(), 1700000000, mark=False)
    dup = R.esl(k1cert)
    dup = dup[:44 - 16] + OTHER_OWNER + dup[44:]
    extra = (dup, R.esl(k1again), R.esl(z))
    pc = scenario(R, S, "accepted", k1pem, k1cert, kernel, grub, extra)
    st = pc.status()
    ok(st.get("offer") is True and st.get("mark") == 0 and st.get("enrolled") is True,
       "status: a key without the mark, enrolled, is offered a renewal")
    rc, t = pc.run("renew 1234")
    k2 = pc.R.S.load_cert(os.path.join(pc.flash, "HADES-SB.NEW.CER"))
    ok(rc == 0 and "restart" in t.split("\n") and pc.get("MokNew") == R.esl(k2) and pc.get("MokTimeout") is not None
       and len(pc.slot_keys()) == 2 and pc.slot_keys()[1][0] == 2048 and pc.starts(),
       "step 1: the new key in the slot, its enrolment asked for, the computer starts as before")
    ok(R.mark_of(k2) == 2 and pc.status().get("offer") is False, "step 1: the new certificate has the mark; no offer now")
    ok(pc.boot("yes"), "step 1: enrolled at the firmware, the computer starts")
    rc, t = pc.run("cancel")
    ok("cancel: not done (the new key is enrolled already" in t, "cancel once the new key is enrolled: not done, said")
    ok(pc.get("MokDel") is not None and pc.get("MokNew") is None and pc.starts() and
       pc.R.esl_certs(pc.get("MokDel")) == [k1cert, k1again],
       "steps 2 and 3: signed with the new key alone; every certificate of the old key, once each, asked to be deleted")
    ok(pc.flash_files() == ["HADES-SB.CER", "HADES-SB.OLD.CER", "hades-sb-renew"], "step 2: the old certificate kept")
    ok(pc.boot("yes"), "step 3: the old key deleted at the firmware, the computer starts")
    rc, t = pc.run()
    ok("renew: done" in t, "the renewal is said done")
    final_ok(pc, k1cert, k2, [z], "accepted")
    # ---- the enrolment refused, given up; refused, asked again
    pc = scenario(R, S, "refused", k1pem, k1cert, kernel, grub, (R.esl(z),))
    pc.run("renew 1111")
    ok(pc.boot("no"), "refused: the computer starts")
    rc, t = pc.run()
    ok("was not enrolled" in t and pc.status()["phase"] == "new", "refused: said, and the renewal waits")
    rc, t = pc.run("retry 2222")
    ok(pc.get("MokNew") is not None and "restart" in t, "retry: the enrolment asked for again")
    pc.boot("no")
    rc, t = pc.run("cancel")
    keys = pc.slot_keys()
    ok("cancel: done" in t and pc.flash_files() == ["HADES-SB.CER"] and len(keys) == 1 and keys[0][1] == k1pem and
       open(pc.slot, "rb").read()[2048:] == b"\n" * 2048 and pc.certs() == [k1cert, z] and pc.starts(),
       "cancel: the new key gone from the slot and the boot partition, MokList as before")
    # ---- the deletion refused: kept, then asked again
    pc = scenario(R, S, "kept", k1pem, k1cert, kernel, grub)
    k1kernel = open(os.path.join(pc.flash, "KERNEL"), "rb").read()
    pc.run("renew 3333")
    pc.boot("yes")
    pc.run()
    ok(pc.boot("no"), "deletion refused: the computer starts")
    rc, t = pc.run()
    ok("still enrolled" in t, "deletion refused: said")
    rc, t = pc.run("keep")
    ok("keep: done" in t and pc.status()["phase"] == "kept" and pc.get("MokDel") is None, "keep: kept, nothing asked")
    k2kernel = open(os.path.join(pc.flash, "KERNEL"), "rb").read()
    open(os.path.join(pc.flash, "KERNEL"), "wb").write(k1kernel)
    ok(pc.starts(), "before the old key is deleted, the kernel signed with it starts")
    rc, t = pc.run("retry 4444")
    ok(pc.get("MokDel") is None and "is not signed with the new key alone" in t,
       "retry with the kernel of the old key in place: the old key is not deleted")
    open(os.path.join(pc.flash, "KERNEL"), "wb").write(k2kernel)
    rc, t = pc.run("retry 4444")
    ok(pc.get("MokDel") is not None and "restart" in t, "retry after keep: the deletion asked for again")
    pc.boot("yes")
    pc.run()
    final_ok(pc, k1cert, pc.R.S.load_cert(os.path.join(pc.flash, "HADES-SB.CER")), [], "kept then retried")
    open(os.path.join(pc.flash, "KERNEL"), "wb").write(k1kernel)
    ok(not pc.starts(), "once the old key is deleted, the kernel signed with it does not start")
    # ---- a MokListRT that is not shim's copy (kept: the attributes of a variable that the system wrote)
    pc = scenario(R, S, "forged", k1pem, k1cert, kernel, grub)
    raw = open(pc.var("MokListRT"), "rb").read()
    open(pc.var("MokListRT"), "wb").write(struct.pack("<I", 7) + raw[4:])
    rc, t = pc.run("renew 6666")
    ok(rc == 1 and "not those of shim's copy" in t and pc.get("MokNew") is None and pc.flash_files() == ["HADES-SB.CER"],
       "a MokListRT that is not shim's copy: nothing done")
    # ---- the files of a renewal gone (the installer for Windows writes a boot partition of its own when it updates)
    pc = scenario(R, S, "lost", k1pem, k1cert, kernel, grub, (R.esl(z),))
    pc.run("renew 8888")
    pc.boot("yes")
    for f in ("HADES-SB.NEW.CER", "hades-sb-renew"):
        os.unlink(os.path.join(pc.flash, f))
    ok(pc.status()["offer"] is True, "files gone, the new key enrolled: the renewal is offered")
    rc, t = pc.run("renew 9999")
    ok("goes on" in t and pc.get("MokDel") is not None and pc.get("MokNew") is None and pc.starts(),
       "files gone, the new key enrolled: taken up again (no second new key; the old one asked to be deleted)")
    pc.boot("yes")
    pc.run()
    cur = S.load_cert(os.path.join(pc.flash, "HADES-SB.CER"))
    final_ok(pc, k1cert, cur, [z], "taken up again")
    ok(sorted(pc.certs()) == sorted([cur, z]), "taken up again: nothing else enrolled")
    pc = scenario(R, S, "lost-new", k1pem, k1cert, kernel, grub)
    pc.run("renew 8888")
    first = pc.get("MokNew")
    pc.boot("no")
    for f in ("HADES-SB.NEW.CER", "hades-sb-renew"):
        os.unlink(os.path.join(pc.flash, f))
    rc, t = pc.run("renew 9999")
    keys = pc.slot_keys()
    ok("cleared" in t and pc.get("MokNew") not in (None, first) and len(keys) == 2 and keys[0][1] == k1pem,
       "files gone, the new key not enrolled: what was left cleared, a renewal begins")
    renew_rest(pc)
    final_ok(pc, k1cert, S.load_cert(os.path.join(pc.flash, "HADES-SB.CER")), [], "begun again")
    # ---- the files gone once the old key is to be deleted: put back from the record in the storage

    def installer_update(pc):
        """what an update by an installer leaves of the boot partition: KERNEL, GRUB and HADES-SB.CER, no other file"""
        for f in ("HADES-SB.NEW.CER", "HADES-SB.OLD.CER", "hades-sb-renew"):
            if os.path.exists(os.path.join(pc.flash, f)):
                os.unlink(os.path.join(pc.flash, f))
    pc = scenario(R, S, "lost-old", k1pem, k1cert, kernel, grub, (R.esl(z),))
    pc.run("renew 1357")
    pc.boot("yes")
    pc.run()
    rec = open(pc.record, "rb").read() if os.path.exists(pc.record) else b""
    ok(pc.status()["phase"] == "old" and rec.startswith(b"hades-sb-renew record 1\nphase old\ncode 1357\nold ") and
       os.stat(pc.record).st_mode & 0o777 == 0o600, "step 2: the record of the renewal in the storage (phase old), owner only")
    os.unlink(pc.record)
    pc.run()
    ok(os.path.exists(pc.record) and open(pc.record, "rb").read() == rec, "a record that the system removed is made again")
    installer_update(pc)
    ok(pc.boot("yes"), "lost-old: the old key deleted at the firmware, the computer starts")
    rc, t = pc.run()
    ok("taken up again from its record" in t and "renew: done" in t, "files gone in phase old: put back, the renewal ends")
    cur = S.load_cert(os.path.join(pc.flash, "HADES-SB.CER"))
    final_ok(pc, k1cert, cur, [z], "lost-old")
    pc = scenario(R, S, "lost-kept", k1pem, k1cert, kernel, grub)
    pc.run("renew 2468")
    pc.boot("yes")
    pc.run()
    pc.boot("no")
    pc.run()
    pc.run("keep")
    rec = open(pc.record, "rb").read() if os.path.exists(pc.record) else b""
    os.unlink(pc.record)
    pc.run()
    ok(rec.startswith(b"hades-sb-renew record 1\nphase kept\ncode 2468\nold ") and os.path.exists(pc.record) and
       open(pc.record, "rb").read() == rec, "phase kept: a record that a hard reset removed is made again")
    installer_update(pc)
    rc, t = pc.run()
    ok("taken up again" in t and pc.status()["phase"] == "kept" and
       open(os.path.join(pc.flash, "HADES-SB.OLD.CER"), "rb").read() == k1cert and "result:" not in t,
       "files gone in phase kept: put back as kept, nothing said")
    rc, t = pc.run("retry 3579")
    ok(pc.get("MokDel") is not None and "restart" in t, "lost-kept: the deletion asked for again")
    pc.boot("yes")
    pc.run()
    final_ok(pc, k1cert, S.load_cert(os.path.join(pc.flash, "HADES-SB.CER")), [], "lost-kept")
    # ---- records that are not taken: made up without the key, of another computer; one that cannot be checked
    ob = R.new_key()
    other = scenario(R, S, "other-pc", ob, R.make_cert(ob, 1700000000, mark=False), kernel, grub)
    other.run("renew 1111")
    other.boot("yes")
    other.run()
    theirs = open(other.record, "rb").read()
    pc = scenario(R, S, "foreign", k1pem, k1cert, kernel, grub, (R.esl(z),))
    for name, data in (("another computer's record", theirs),
                       ("a record made up without the key", R.record_of(R.new_key(), "old", "1111", z))):
        open(pc.record, "wb").write(data)
        rc, t = pc.run()
        ok("does not check" in t and not os.path.lexists(pc.record) and pc.flash_files() == ["HADES-SB.CER"] and
           pc.get("MokDel") is None and "result:" not in t and pc.status()["offer"] is True,
           name + ": not taken, removed; the computer as before")
    pc = scenario(R, S, "unchecked", k1pem, k1cert, kernel, grub)
    pc.run("renew 1212")
    pc.boot("yes")
    pc.run()
    pc.boot("yes")
    rec = open(pc.record, "rb").read()
    installer_update(pc)
    os.rename(pc.slot, pc.slot + ".away")
    rc, t = pc.run()
    ok("left as it is" in t and open(pc.record, "rb").read() == rec and pc.flash_files() == ["HADES-SB.CER"],
       "no slot in a start: the record left as it is, nothing put back")
    os.rename(pc.slot + ".away", pc.slot)
    rc, t = pc.run()
    ok("taken up again" in t and "renew: done" in t, "the slot back: the record taken, the renewal ends")
    final_ok(pc, k1cert, S.load_cert(os.path.join(pc.flash, "HADES-SB.CER")), [], "unchecked, then taken")
    # ---- an update without Secure Boot: the record removed, nothing said
    pc = scenario(R, S, "no-sb", k1pem, k1cert, kernel, grub)
    pc.run("renew 1212")
    pc.boot("yes")
    pc.run()
    installer_update(pc)
    os.unlink(os.path.join(pc.flash, "HADES-SB.CER"))
    rc, t = pc.run()
    ok(rc == 0 and not os.path.lexists(pc.record) and "result:" not in t and "no longer starts with Secure Boot" in t,
       "without Secure Boot: the record removed, and the settings told nothing")
    # ---- the old key is never asked to be deleted where it is the key in use
    pc = scenario(R, S, "in-use", k1pem, k1cert, kernel, grub)
    pc.run("renew 1212")
    pc.boot("yes")
    pc.run()
    pc.boot("no")
    open(os.path.join(pc.flash, "HADES-SB.OLD.CER"), "wb").write(open(os.path.join(pc.flash, "HADES-SB.CER"), "rb").read())
    rc, t = pc.run("retry 1313")
    ok("of the key in use" in t and pc.get("MokDel") is None, "an old certificate of the key in use: not deleted")
    # ---- a key taken away from the computer
    foreign = z.replace(b"LibreELEC Hades Secure Boot", b"Another system's Secure key")
    pc = scenario(R, S, "forget", k1pem, k1cert, kernel, grub, (R.esl(z), R.esl(foreign)))
    keys = {k["name"]: k for k in pc.status()["keys"]}
    mine, other = (next((k for k in keys.values() if k["name"] == R.common_name(c)), {}) for c in (k1cert, z))
    ok(mine.get("own") is True and other.get("own") is False and mine["name"].startswith("LibreELEC Hades Secure Boot 2023-") and
       not any("Another" in n for n in keys), "forget: the settings see the keys of LibreELEC Hades, and which is the drive's")
    files = {f: open(os.path.join(pc.flash, f), "rb").read() for f in ("KERNEL", "EFI/BOOT/grubx64.efi", "HADES-SB.CER")}
    slot = open(pc.slot, "rb").read()
    for bad in ("forget 1234", "forget 1234 " + "0" * 16, "forget 1234 " + R.key_id(foreign), "forget 12 " + mine["id"],
                "forget 1234 " + mine["id"] + " x", "keep " + mine["id"]):
        rc, t = pc.run(bad)
        ok(pc.get("MokDel") is None and "restart" not in t.split("\n") and "result: sbkey" in t, "forget: taken as nothing: " + bad)
    rc, t = pc.run("forget 1234 " + other["id"])
    ok(rc == 0 and "restart" in t.split("\n") and pc.get("MokDel") == R.esl(z) and "code 1234" in t,
       "forget: the deletion of that key alone asked for, with its code")
    rc, t = pc.run("forget 1234 " + mine["id"])
    ok("waiting already" in t and pc.get("MokDel") == R.esl(z), "forget: not while the firmware has a question to ask")
    ok(pc.boot("no") and z in pc.certs(), "forget: a no at the firmware leaves the key, and the computer starts")
    pc.run("forget 2345 " + other["id"])
    ok(pc.boot("yes") and pc.certs() == [k1cert, foreign], "forget: a yes deletes it alone, and the computer starts")
    pc.run("forget 3456 " + mine["id"])
    ok(not pc.boot("yes") and pc.certs() == [foreign] and pc.status()["enrolled"] is False and pc.status()["keys"] == [
        k for k in pc.status()["keys"] if not k["own"]],
       "forget: the key of the drive: shim no longer starts it on this computer")
    ok(files == {f: open(os.path.join(pc.flash, f), "rb").read() for f in files} and open(pc.slot, "rb").read() == slot and
       pc.flash_files() == ["HADES-SB.CER"], "forget: nothing changed on the drive")
    pc.moklist += R.esl(k1cert)
    ok(pc.boot(), "forget: its certificate enrolled again, the drive starts as before")
    pc.run("renew 4567")
    rc, t = pc.run("forget 5678 " + mine["id"])
    ok("a renewal of the key is under way" in t and pc.get("MokDel") is None, "forget: not while the key is being replaced")
    # ---- a write of the slot that a power cut left half done (blocks of 1024 bytes: only the first, or the last)
    for name, first in (("torn-first", True), ("torn-last", False)):
        pc = scenario(R, S, name, k1pem, k1cert, kernel, grub, (R.esl(z),))
        pc.run("renew 7777")
        pc.boot("yes")
        real = R.slot_write

        def torn(path, at, data, real=real, first=first):
            if not (at == len(R.SLOT_MAGIC) if first else (at == R.SECOND and not data.strip(b"\n"))):
                return real(path, at, data)
            fd = os.open(path, os.O_WRONLY)
            if first:
                os.pwrite(fd, data[:1024 - at], at)
            else:
                os.pwrite(fd, data[1024:], at + 1024)
            os.close(fd)
            raise Cut()
        R.slot_write = torn
        try:
            pc.run()
            cut = False
        except Cut:
            cut = True
        finally:
            R.slot_write = real
        raw = open(pc.slot, "rb").read()
        if first:
            shape = S.spki_or_none(S.pem_blocks(raw)[0][1]) is None
        else:
            shape = raw[2048:2048 + len(S.PEM_BEGIN)] == S.PEM_BEGIN and S.PEM_END not in raw[2048:]
        ok(cut and shape, name + ": a write of the slot cut in the middle (what it leaves: %s)" %
           [p[0] for p in S.pem_blocks(raw)])
        ok(pc.boot("yes"), name + ": the computer starts after it")
        renew_rest(pc, done=1)
        final_ok(pc, k1cert, S.load_cert(os.path.join(pc.flash, "HADES-SB.CER")), [z], name)
    # ---- a variable that the firmware does not take: what was written is deleted, the password before its request
    pc = scenario(R, S, "not-taken", k1pem, k1cert, kernel, grub)
    real_w, real_d = R.Efivars.write, R.Efivars.delete
    order = []

    def full(self, name, data):
        if name == "MokTimeout":
            raise OSError(28, "No space left on device")
        return real_w(self, name, data)

    def gone(self, name):
        order.append(name)
        return real_d(self, name)
    R.Efivars.write, R.Efivars.delete = full, gone
    try:
        rc, t = pc.run("renew 1212")
    finally:
        R.Efivars.write, R.Efivars.delete = real_w, real_d
    ok("renew: failed" in t and order[:2] == ["MokAuth", "MokNew"] and pc.get("MokNew") is None and
       pc.get("MokAuth") is None and pc.flash_files() == ["HADES-SB.CER"] and
       open(pc.slot, "rb").read()[2048:] == b"\n" * 2048 and pc.status()["phase"] is None,
       "a variable not taken: everything undone, the password deleted before its request")
    # ---- a key of 2.0
    m = R.new_key()
    pc = scenario(R, S, "marked", m, R.make_cert(m, 1800000000), kernel, grub)
    rc, t = pc.run("renew 5555")
    ok("not needed" in t and pc.get("MokNew") is None and pc.flash_files() == ["HADES-SB.CER"] and
       pc.status()["offer"] is False, "a key with the mark: not renewed, not offered")
    if quick:
        return
    # ---- a power cut before each write
    total = count_writes(R, S, k1pem, k1cert, kernel, grub)
    ok(total > 15, "power cuts: %d writes in a whole renewal" % total)
    bad = []
    for n in range(1, total + 1):
        pc = scenario(R, S, "cut", k1pem, k1cert, kernel, grub, (R.esl(z),))
        why = cut_run(R, S, pc, n, z, k1cert)
        if why:
            bad.append("cut %d: %s" % (n, why))
    ok(not bad, "power cuts: before each of the %d writes, the computer starts and the renewal ends well%s" %
       (total, (" (" + "; ".join(bad[:3]) + ")") if bad else ""))


class Counter:
    def __init__(self, R, S, at=None):
        self.n, self.at, self.saved = 0, at, []
        for owner, name in ((S, "write_checked"), (R, "slot_write"), (R.Efivars, "write"), (R.Efivars, "delete"),
                            (R, "remove"), (R, "record_write")):
            real = getattr(owner, name)
            self.saved.append((owner, name, real))
            setattr(owner, name, self.wrap(real))

    def wrap(self, real):
        def f(*a, **k):
            self.n += 1
            if self.at is not None and self.n == self.at:
                raise Cut()
            return real(*a, **k)
        return f

    def undo(self):
        for owner, name, real in self.saved:
            setattr(owner, name, real)


def count_writes(R, S, k1pem, k1cert, kernel, grub):
    pc = scenario(R, S, "count", k1pem, k1cert, kernel, grub)
    c = Counter(R, S)
    try:
        renew_all(pc, k1cert)
    finally:
        c.undo()
    return c.n


def cut_run(R, S, pc, n, z, k1cert):
    """the whole renewal with a power cut before the n-th write; then starts until it ends. '' or what went wrong"""
    c = Counter(R, S, n)
    plan = ["renew 1234", None, None]
    try:
        for i, req in enumerate(plan):
            try:
                pc.run(req)
            except Cut:
                c.undo()
                if not pc.starts():
                    return "the computer does not start after the cut"
                break
            if not pc.boot("yes"):
                return "the computer does not start"
        else:
            c.undo()
    finally:
        c.undo()
    # after the cut: starts as they come, each question answered yes; the person asks again if it was lost
    for _ in range(6):
        if not pc.boot("yes"):
            return "a start after the cut is refused"
        rc, t = pc.run()
        st = pc.status()
        # (the init runs it as long as a record is left in the storage)
        if st["phase"] is None and not os.path.lexists(pc.record):
            break
        if "was not enrolled" in t:
            pc.run("retry 1234")
        elif "still enrolled" in t:
            pc.run("retry 1234")
    st = pc.status()
    if st["phase"] is not None:
        return "the renewal does not end (phase %s)" % st["phase"]
    cur = S.load_cert(os.path.join(pc.flash, "HADES-SB.CER"))
    keys = pc.slot_keys()
    if len(keys) != 1 or keys[0][0] != 24 or S.spki_of_key(keys[0][1]) != S.cert_spki(cur):
        return "the slot does not hold the key of HADES-SB.CER alone"
    if pc.flash_files() != ["HADES-SB.CER"] or os.path.lexists(pc.record):
        return "files of the renewal left: %s, record %s" % (pc.flash_files(), os.path.lexists(pc.record))
    if z not in pc.certs() or not pc.starts():
        return "MokList or the start"
    spkis = [S.cert_spki(x) for x in pc.certs()]
    if spkis.count(S.cert_spki(cur)) < 1 or (R.mark_of(cur) == 2 and S.cert_spki(k1cert) in spkis):
        return "the old key is still enrolled next to the new one"
    return ""


# The mutations: (name, text of hades-sb-renew, its replacement)
MUTANTS = [
    ("R1", "            if enrolled and any(p.pem is not None for p in new):\n                out.result(\"cancel: not done",
     "            if False:\n                out.result(\"cancel: not done"),
    ("R2", "    old = unique(spki_in(certs, S.cert_spki(cert1)))", "    old = [c for c in certs if c == cert1]"),
    ("R3", "    if mark_of(cur) >= 2 and first.pem is not None and tpm == first.kept:", "    if False:"),
    ("R4", "    if box.cert(OLD_CER) != cert1:\n        box.put(OLD_CER, cert1)\n    if cur != cert2:\n        box.put(CUR_CER, cert2)",
     "    if cur != cert2:\n        box.put(CUR_CER, cert2)\n    if box.cert(OLD_CER) != cert1:\n        box.put(OLD_CER, cert1)"),
    ("R5", "        if not signed_by(f, cert2):\n            raise Stop(", "        if False:\n            raise Stop("),
    ("R6", "    out[\"offer\"] = bool(out.get(\"enrolled\")) and out[\"mark\"] < 2 and out[\"phase\"] is None",
     "    out[\"offer\"] = bool(out.get(\"enrolled\")) and out[\"phase\"] is None"),
    ("R7", "        slot_write(box.slot, SECOND, b\"\\n\" * (SLOT_SIZE - SECOND))\n    remove(", "        pass\n    remove("),
    ("R8", "    box.set_state(\"new\", code)\n    try:", "    try:"),
    ("R9", "            if v[0] != ATTR_MIRROR:", "            if False:"),
    ("R10", "        box.vars.ask([(\"MokNew\", new), (\"MokAuth\", auth_of(new, code))], out)\n    except",
     "        box.vars.ask([(\"MokNew\", new), (\"MokAuth\", auth_of(new, \"0000\"))], out)\n    except"),
    ("R11", "        if mine:\n", "        if False:\n"),
    ("R12", "    if raw[SECOND:] != b\"\\n\" * (SLOT_SIZE - SECOND):\n        slot_write(box.slot, SECOND, b\"\\n\" * (SLOT_SIZE - SECOND))\n    # (the record",
     "    if [p for p in S.pem_blocks(raw) if p[0] >= SECOND]:\n        slot_write(box.slot, SECOND, b\"\\n\" * (SLOT_SIZE - SECOND))\n    # (the record"),
    ("R13", "        slot_write(box.slot, SECOND, b\"\\n\" * (SLOT_SIZE - SECOND))\n        out.log(\"what",
     "        raise Stop(\"the key slot holds two keys\")\n        out.log(\"what"),
    ("R14", "            for name in reversed(written):", "            for name in written:"),
    ("R15", "    keep_record(box, \"old\", code, cert1)\n    box.set_state(\"old\", code)\n    remove(",
     "    box.set_state(\"old\", code)\n    remove("),
    ("R16", "    if not hmac.compare_digest(lines[4][4:], hmac.new(record_key(pem), body, hashlib.sha256).hexdigest()):",
     "    if False:"),
    ("R17", "    remove(box.record)\n    out.result(\"renew: done", "    out.result(\"renew: done"),
    ("R18", "    if S.cert_spki(cert1) == S.cert_spki(cert2):\n        raise Stop(\"the old certificate",
     "    if False:\n        raise Stop(\"the old certificate"),
    ("R19", "    except (OSError, Stop) as e:\n        out.log(\"the record of a renewal is left as it is",
     "    except (OSError, Stop) as e:\n        remove(box.record)\n        out.log(\"the record of a renewal is left as it is"),
    ("R20", "        remember(box, out, \"kept\", saved, cert1)\n", ""),
    ("R21", "        recover(box, out)\n        if verb:", "        if verb:"),
    ("R22", "    if phase in (\"old\", \"kept\"):\n        # (a record that", "    if phase == \"old\":\n        # (a record that"),
    ("R23", "if key_id(c) == which and common_name(c).startswith(NAME_START)]", "if key_id(c) == which]"),
    ("R24", "    if not found:\n        out.result(\"forget: not", "    if False:\n        out.result(\"forget: not"),
    ("R25", "        if phase is None:\n            forget(", "        if True:\n            forget("),
    ("R26", "\"own\": S.cert_spki(c) == S.cert_spki(cur)}", "\"own\": True}"),
]
# ... and of hades-sb-sign
SIGN_MUTANTS = [
    ("S1", "    for _, pem in pem_blocks(raw):\n        if spki_or_none(pem) == want:",
     "    for _, pem in pem_blocks(raw)[:1]:\n        if True:"),
    ("S2", "        struct.pack_into(\"<II\", out, self.sigdir_at, 0, 0)\n        csum", "        csum"),
    ("S3", "        if e < 0:\n            return out\n", "        if e < 0:\n            raise ValueError(\"a private key without its end\")\n"),
    ("S4", "    except RuntimeError:\n        return None", "    except KeyError:\n        return None"),
    ("S5", "        openssl_with_key([\"pkey\", \"-in\", \"{key}\", \"-check\", \"-noout\"], pem)\n", ""),
]
# the mutations that only the whole run catches (the power cuts, the signer's own checks)
FULL = ("R4", "S1", "S2", "S5")


def setup(renew_src, sign_src, d):
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d)
    open(os.path.join(d, "hades-sb-renew"), "w").write(renew_src)
    open(os.path.join(d, "hades-sb-sign"), "w").write(sign_src)
    R = load("renew_" + os.path.basename(d), os.path.join(d, "hades-sb-renew"))
    return R, R.S


def main():
    global VENDOR_PAIR
    os.makedirs(WORK, exist_ok=True)
    renew_src = open(os.path.join(SCRIPTS, "hades-sb-renew")).read()
    sign_src = open(os.path.join(SCRIPTS, "hades-sb-sign")).read()
    R, S = setup(renew_src, sign_src, os.path.join(WORK, "prog"))
    p = R.new_key()
    VENDOR_PAIR = (p, R.make_cert(p, 1600000000, mark=False))
    t0 = time.time()
    checks(R, S, False)
    print("(the checks took %.0f s)" % (time.time() - t0))
    n_before = len(FAILS)
    for name, old, new in MUTANTS + SIGN_MUTANTS:
        target = renew_src if name.startswith("R") else sign_src
        if target.count(old) != 1:
            ok(False, "mutation %s: its text is not once in the program" % name)
            continue
        r, s = (renew_src.replace(old, new), sign_src) if name.startswith("R") else (renew_src, sign_src.replace(old, new))
        Rm, Sm = setup(r, s, os.path.join(WORK, "mut"))
        saved = list(FAILS)
        with redirect_stdout(io.StringIO()):
            try:
                checks(Rm, Sm, name not in FULL)
                caught = len(FAILS) > len(saved)
            except Exception as e:  # a mutation may also break the program outright
                caught = True
        del FAILS[len(saved):]
        ok(caught, "mutation %s caught" % name)
    shutil.rmtree(os.path.join(WORK, "mut"), ignore_errors=True)
    print("ALL PASSED" if not FAILS else "%d FAILED" % len(FAILS))
    return 0 if not FAILS else 1



if __name__ == "__main__":
    sys.exit(main())
