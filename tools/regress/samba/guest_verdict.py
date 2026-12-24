# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Verdict of guest_test.sh: what samba-config opens to a guest, as testparm reads it and as smbd lets it in.

Usage: guest_verdict.py <outputs>
Each check names what it needs; one whose outputs are missing fails (nothing passes by having been left out), and so
does a case where samba-config of the test did not end with status 0. The last line says how many checks passed and
how many failed, out of all of them.
"""
import pathlib
import re
import sys

OUT = pathlib.Path(sys.argv[1])
# the shares of media of the template (and the drive); the shares that can change the system
MEDIA = {"Videos", "Music", "TV Shows", "Recordings", "Downloads", "Pictures", "Emulators", "Screenshots", "Picons",
         "USBDISK"}
GUIDE = "Update - Help"
SYSTEM = ("Update", "Configfiles", "Userdata", "Logfiles", "Backup", "Kodi-Failed")
# the shares of the user's own configuration that are not of media (where their paths lead)
OWN_CLOSED = ("Everything", "Linked", "DotDot", "VideoLink", "Inherit", "OnlyGuest", "Included")


class Missing(Exception):
    pass


def text(name):
    p = OUT / name
    if not p.is_file():
        raise Missing(f"no {name}")
    return p.read_text(encoding="utf-8", errors="surrogateescape")


def ran(case, variant="test"):
    rc = text(f"{variant}-{case}.rc").strip()
    if variant == "test" and rc != "0":
        raise Missing(f"samba-config ended with status {rc} in the case {case}")


def guests(case):
    """The shares that let a guest in, as testparm read the smb.conf of the case (a share takes "guest ok" and "guest
    only" from [global] where it does not set them)."""
    ran(case)
    err = text(f"test-{case}.tperr")
    if "Loaded services file OK." not in err:
        raise Missing(f"testparm cannot load the smb.conf of the case {case}")
    sections, cur = [], None
    for line in text(f"test-{case}.tp").splitlines():
        m = re.match(r"^\[(.*)\]$", line)
        if m:
            cur = (m.group(1), {})
            sections.append(cur)
            continue
        m = re.match(r"^\t(.+?) = (.*)$", line)
        if m and cur is not None:
            cur[1][m.group(1)] = m.group(2)
    glob = dict(sections[0][1]) if sections and sections[0][0] == "global" else {}
    if case in ("media", "upgrade"):
        found = [p for name, p in sections if name == GUIDE]
        if len(found) != 1:
            raise Missing(f"{case}: expected exactly one help share")
        actual = {**glob, **found[0]}
        for key, value in {"guest ok": "Yes", "read only": "Yes", "follow symlinks": "No",
                           "path": "/usr/share/hades/samba-help"}.items():
            if actual.get(key) != value:
                raise Missing(f"{case}: {GUIDE} {key} should be {value}, got {actual.get(key)}")
    elif any(name == GUIDE for name, _ in sections):
        raise Missing(f"{case}: unexpected help share")
    return {n for n, p in sections if n != "global" and
            "Yes" in (p.get("guest ok", glob.get("guest ok")), p.get("guest only", glob.get("guest only")))}


E2E = None


def asked(case, who, share):
    """What smbd answered to who for share in the case: OK, or the NT_STATUS of the refusal."""
    global E2E
    if E2E is None:
        E2E = {}
        for line in text("test-e2e").splitlines():
            parts = line.split(" ")
            if len(parts) == 4:
                E2E[tuple(parts[:3])] = parts[3]
    if (case, "smbd", "did-not-start") in E2E:
        raise Missing(f"smbd did not start in the case {case}")
    try:
        return E2E[(case, who, share)]
    except KeyError:
        raise Missing(f"no answer for {who} at [{share}] in the case {case}") from None


def same(case, added=None):
    """The smb.conf, the user map and the settings of the service as the reference's; added: a line of the settings
    that the test writes and the reference does not (it is checked on its own)."""
    ran(case)
    ran(case, "ref")
    diff = [k for k in ("conf", "map") if text(f"test-{case}.{k}") != text(f"ref-{case}.{k}")]
    svc = [line for line in text(f"test-{case}.svc").splitlines() if line != added]
    if svc != text(f"ref-{case}.svc").splitlines():
        diff.append("svc")
    return not diff, f"differs from the reference in {', '.join(diff)}" if diff else \
        f"the smb.conf ({len(text(f'test-{case}.conf'))} bytes), the user map and the settings as the reference's" + \
        (f" (and {added})" if added else "")


def svc_has(case, *lines):
    ran(case)
    have = text(f"test-{case}.svc").splitlines()
    gone = [line for line in lines if line not in have]
    return not gone, f"not in the settings of the service: {gone}" if gone else f"in the settings: {', '.join(lines)}"


def answers(case, want, pairs):
    got = {(who, share): asked(case, who, share) for who, share in pairs}
    wrong = {f"{who}@{share}": r for (who, share), r in got.items() if r != want}
    return not wrong, f"not {want}: {wrong}" if wrong else f"{want} for {len(got)}: " + \
        ", ".join(sorted({f'{w}@{s}' for w, s in got}))


def refused(case, pairs):
    got = {(who, share): asked(case, who, share) for who, share in pairs}
    wrong = {f"{who}@{share}": r for (who, share), r in got.items() if r == "OK" or not r.startswith("NT_STATUS_")}
    return not wrong, f"let in: {wrong}" if wrong else "refused: " + \
        ", ".join(sorted(f"{w}@{s} {r}" for (w, s), r in got.items()))


def set_is(case, want):
    got = guests(case)
    return got == want, f"open to a guest: {sorted(got)}" + ("" if got == want else
                                                              f"; not open: {sorted(want - got)}, open and not media: {sorted(got - want)}")


def upgrade():
    ok, why = svc_has("upgrade", 'SAMBA_USERNAME="libreelec"', 'SAMBA_GUEST_ALL="false"')
    if not ok:
        return ok, why
    pw = [line for line in text("test-upgrade.svc").splitlines() if line.startswith("SAMBA_PASSWORD=")]
    if len(pw) != 1 or not re.fullmatch(r'SAMBA_PASSWORD="[A-Za-z0-9]{16}"', pw[0]):
        return False, f"no password of 16 letters and digits made: {pw}"
    ok, why = set_is("upgrade", MEDIA | {GUIDE})
    if not ok:
        return ok, why
    ok2, why2 = answers("upgrade", "OK", [("user", "Configfiles"), ("user", "Videos"), ("anon", "Videos")])
    ok3, why3 = answers("upgrade", "NT_STATUS_ACCESS_DENIED", [("anon", "Configfiles"), ("stranger", "Backup")])
    return ok2 and ok3, f"a password made; only media and read-only help open to a guest; {why2}; {why3}"


def tpfail():
    log = text("test-tpfail.log")
    if "WARNING: testparm cannot read the configuration of Samba" not in log:
        return False, "no line in the journal that says why every share asks for the password"
    return set_is("tpfail", set())


def wires(case, **want):
    """What went by on the wire of the case, as <who>_<share>=<answer>: "clear", "not-clear" (encrypted) or
    "refused"."""
    ran(case)
    got = {k: asked(case, *k.split("_")) for k in want}
    got = {k: "refused" if v.startswith("NT_STATUS_") else v for k, v in got.items()}
    wrong = {k: v for k, v in got.items() if v != want[k]}
    return not wrong, f"not as wanted: {wrong}" if wrong else ", ".join(f"{k} {v}" for k, v in sorted(got.items()))


def encrypt_is(case, **want):
    """The encryption of sections ("globals" is [global]), as testparm read the smb.conf of the case: a share that
    says none of its own has the one of [global]."""
    ran(case)
    got = {}
    for name, body in re.findall(r"^\[(.*)\]\n((?:(?!\[).*\n?)*)", text(f"test-{case}.tp"), re.M):
        m = re.search(r"^\tserver smb encrypt = (.*)$", body, re.M)
        got["globals" if name == "global" else name] = m.group(1) if m else got.get("globals", "default")
    wrong = {k: got.get(k) for k, v in want.items() if got.get(k) != v}
    return not wrong, f"not as wanted: {wrong}" if wrong else f"{want}"


GUESTS = ("anon", "stranger")
CHECKS = [
    ("1", "with a password, as before", lambda: same("secure")),
    ("2", "Samba off, as before", lambda: same("off")),
    ("3", "every share without a password (SAMBA_GUEST_ALL=\"true\"), as before", lambda: same("all")),
    ("4a", "after an update, Network access As in LibreELEC: every share, as before",
     lambda: same("upgradele", 'SAMBA_GUEST_ALL="true"')),
    ("4b", "after an update, Network access As in LibreELEC: SAMBA_GUEST_ALL=\"true\" kept",
     lambda: svc_has("upgradele", 'SAMBA_GUEST_ALL="true"')),
    ("5", "without a password: only media and read-only help open to a guest (testparm)", lambda: set_is("media", MEDIA | {GUIDE})),
    ("6", "without a password: smbd lets a guest into the media shares",
     lambda: answers("media", "OK", [(w, s) for w in GUESTS for s in ("Videos", "USBDISK")])),
    ("7", "without a password: smbd refuses a guest at the shares that can change the system",
     lambda: answers("media", "NT_STATUS_ACCESS_DENIED", [(w, s) for w in GUESTS for s in SYSTEM])),
    ("8a", "without a password: the user and the password reach every share",
     lambda: answers("media", "OK", [("user", s) for s in ("Videos", "USBDISK", "Configfiles", "Userdata", "Backup")])),
    ("8b", "without a password: a wrong password is refused, not taken as a guest",
     lambda: answers("media", "NT_STATUS_LOGON_FAILURE", [("wrongpw", "Videos"), ("wrongpw", "Configfiles")])),
    ("9", "after an update, without a password: a login made, only media and read-only help open to a guest", upgrade),
    ("10", "a configuration of the user's own: the media shares only open to a guest (testparm)",
     lambda: set_is("userconf", MEDIA | {"Sub"})),
    ("11", "a configuration of the user's own: smbd refuses a guest where a path leads out of the media",
     lambda: (lambda a, b: (a[0] and b[0], f"{a[1]}; {b[1]}"))(
         answers("userconf", "NT_STATUS_ACCESS_DENIED", [("anon", s) for s in OWN_CLOSED + SYSTEM]),
         answers("userconf", "OK", [("anon", "Sub"), ("anon", "Videos")]))),
    ("12", "testparm cannot read the file: no share open to a guest, and the journal says why", tpfail),
    ("13", "with a password: smbd refuses a guest, lets the user in",
     lambda: (lambda a, b: (a[0] and b[0], f"{a[1]}; {b[1]}"))(
         refused("secure", [(w, s) for w in GUESTS for s in ("Videos", "Configfiles")]),
         answers("secure", "OK", [("user", "Videos"), ("user", "Configfiles")]))),
    ("14", "every share without a password: smbd lets a guest in everywhere",
     lambda: answers("all", "OK", [(w, s) for w in GUESTS for s in ("Videos", "USBDISK") + SYSTEM
                                    if s != "Logfiles"])),
    ("15", "encryption off: nobody is encrypted, nobody is left out",
     lambda: wires("secure", today_Videos="clear", old_Videos="clear", today_Configfiles="clear",
                   old_Configfiles="clear", todayguest_Videos="refused")),
    ("16", "encryption where the device can: one of today is encrypted, an old one still gets in",
     lambda: wires("encdes", today_Videos="not-clear", today_Configfiles="not-clear", old_Videos="clear",
                   old_Configfiles="clear")),
    ("16b", "encryption where the device can: who tries without a user is answered as before, not cut off",
     lambda: answers("encdes", "NT_STATUS_ACCESS_DENIED", [("todayguest", "Videos"), ("oldguest", "Videos")])),
    ("17", "encryption always, with a password (the highest protocol set to SMB2): encrypted or refused",
     lambda: wires("encreq", today_Videos="not-clear", today_Configfiles="not-clear", old_Videos="refused",
                   old_Configfiles="refused", todayguest_Videos="refused")),
    ("18", "encryption always, the media shares without a password: a guest reaches them, a login of the other "
     "shares is encrypted or refused",
     lambda: wires("encmedia", todayguest_Videos="clear", oldguest_Videos="clear", today_Videos="not-clear",
                   today_Configfiles="not-clear", old_Configfiles="refused", todayguest_Configfiles="refused")),
    ("19", "encryption always, every share without a password: a guest reaches every share, as before",
     lambda: wires("encall", todayguest_Videos="clear", oldguest_Videos="clear", todayguest_Configfiles="clear",
                   oldguest_Configfiles="clear")),
    ("20", "encryption off, a configuration of the user's own that asks for it: as before", lambda: same("encown")),
    ("21", "encryption always, over a line of the user's own configuration that turns it off",
     lambda: encrypt_is("encuser", globals="required", Videos="required")),
    ("22", "encryption where the device can, a share of the user's own that must be encrypted: it stays so",
     lambda: encrypt_is("encshare", Mine="required", Videos="desired", Configfiles="desired")),
]


def main():
    passed = failed = 0
    for cid, what, fn in CHECKS:
        try:
            ok, why = fn()
        except Missing as e:
            ok, why = False, str(e)
        if ok:
            passed += 1
            print(f"  ok   {cid} {what}: {why}")
        else:
            failed += 1
            print(f"  FAIL {cid} {what}: {why}")
    print(f"GUEST: {passed} checks passed, {failed} failed")
    sys.exit(1 if failed or passed != len(CHECKS) else 0)


main()
