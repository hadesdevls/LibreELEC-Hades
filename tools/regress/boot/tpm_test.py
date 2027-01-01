#!/usr/bin/python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# hades-tpm (packages/sysutils/hades-verity/src/hades-tpm.c), the Secure Boot key of the computer kept in its TPM, against a
# TPM of software (swtpm, through tpm_lab.py), with no kernel in between: what the kernel lets through is
# another matter (security/hades/tpm.c: tpm_gate_test.py). In what starts the TPM gives the key and in what it does
# not; the TPM of a computer that has Windows, of one with another Linux, and one that nobody uses, everything that can be
# seen of it the same after each thing that is done, and what the others keep in it opening as before; a TPM that is slow, busy, wrong or
# that never answers; what is on the drive damaged, or half written by a power cut.
#
# usage: tpm_test.py HADES-TPM.C PATCH-OF-THE-KERNEL WORK [MUTATION...]      (the patch: its list of what a program may ask for)
import hashlib
import os
import re
import shutil
import struct
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.realpath(__file__)))
import tpm_lab
from tpm_lab import Tpm, Between, Refused, b2, un2, OWNER, PLATFORM, LOCKOUT, PW, SRK_ECC, SRK_RSA, SIGN_ECC, P

SRC, PATCH = sys.argv[1:3]
W = os.path.abspath(sys.argv[3])
ONLY = sys.argv[4:]
MAGIC = b'hades-tpm-key 1\n'
LINE = b'hades-secureboot-slot 1\n'
ON = (7, b'Secure Boot on, its keys'), (7, b'dbx of October')
K1, K2 = (7, b'the key of before'), (7, b'the new key')
THIS = ON + (K1,)
fails = []
oks = 0


def check(ok, what, more=''):
    global oks
    if ok:
        oks += 1
        print('ok ', what)
    else:
        fails.append(what)
        print('FAIL', what, str(more)[:600])
    sys.stdout.flush()


# (what: name, what is wrong in it, what is there, what is put in its place)
MUTANTS = [
    ('P1', 'the key is of any start: PCR 11 is not in the policy', 'put(m, (uint8_t[]){ 1 << PCR_KEYS, 1 << (PCR_INIT - 8), 0 }, 3);\n}',
     'put(m, (uint8_t[]){ 1 << PCR_KEYS, m->n > 20 ? 0 : 1 << (PCR_INIT - 8), 0 }, 3);\n}'),
    ('P2', 'the init closes nothing', '	if (!must(0x182, true, &m, &r, "close it") || !read_pcrs()) /* TPM2_PCR_Extend */\n		return false;\n	return memcmp(before, S->pcr11, HASH) ? true :',
     '	return true ? true :'),
    ('P3', 'the TPM is asked for what it will refuse',
     '	if (memcmp(r->pcr11, S->pcr11, HASH))\n		return fail("closed: the TPM is closed in this start already"), -1;\n', '	return 0;\n'),
    ('P4', 'a failed try would be counted (no noDA)', '#define SEALED_ATTRS 0x00000492u', '#define SEALED_ATTRS 0x00000092u'),
    ('P5', 'the owner is asked for with a password that is wrong', '	if (owner & 1)\n', '	if (0)\n'),
    ('P6', 'what was loaded stays loaded', '	forget(object);\n	wipe(&a', '	wipe(&a'),
    ('P7', 'another TPM is not told apart', '	if (!is || n != r->namen || memcmp(name, r->name, n)) {', '	if (!is) {'),
    ('P8', 'a damaged key is given', '				if (diff) {\n', '				if (0) {\n'),
    ('P9', 'the wrapping of before is written over while it is the one in use',
     'memcmp(w[1].pcr7, S->pcr7, HASH) || !memcmp(w[0].pcr7, S->pcr7, HASH)', '0'),
    ('P10', 'the wrapping of before stays', '	if (!wrapped(w) || !wrapped(w + 1) ||', '	if (1 ||'),
    ('P11', 'the PCRs of SHA-256 are not looked at', '	if (!bank)\n', '	if (0)\n'),
    ('P12', 'a TPM that does not answer is waited for', '		r = poll(&f, 1, limit * 1000);', '		r = poll(&f, 1, limit * 100000);'),
    ('P13', 'the second wrapping is not made', '(!S->two || wrap_make(', '(1 || wrap_make('),
    ('P14', 'a root key that another system left with a policy of its own is used', '(attrs & 0x00070452) == 0x00030452', '1'),
    ('P15', 'a TPM that did not answer is taken for none', '	if (!access(TABLE, F_OK))\n', '	if (0)\n'),
    ('P16', 'the record of another storage is given', ' && p->r.keyn == HASH && !memcmp(p->r.id, want, HASH);', ' && p->r.keyn == HASH;'),
    ('P17', 'the secret of a storage is kept in the clear', '	crypt_key(S->secret, key, r->key, HASH);\n', '	memcpy(r->key, key, HASH);\n'),
]


def build(src, out, *more):
    r = subprocess.run(['gcc', '-O1', '-g', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        '-DHADES_TEST', '-DLIMIT_OPEN=2', '-DLIMIT_SEAL=2', '-DLIMIT_CLOSE=2',
                        '-DGATE="gate"', '-DDEVICE="tpmrm0"', '-DTABLE="TPM2"', '-I', os.path.dirname(os.path.realpath(SRC)), '-o', out, src, *more],
                       capture_output=True, text=True)
    return r.returncode == 0, r.stderr


class Tool:
    def __init__(self, prog):
        self.prog = prog

    def __call__(self, tpm, *a, inp=None, change=None, busy=None):
        b = Between(tpm, change, busy)
        t = time.time()
        r = subprocess.run([self.prog, *a], input=inp, capture_output=True, pass_fds=[b.fd.fileno()],
                           env={'HADES_TPM_FD': str(b.fd.fileno()), 'ASAN_OPTIONS': 'detect_leaks=0:exitcode=99'}, timeout=60)
        r.took = time.time() - t
        b.close()
        r.codes = b.codes
        r.said = r.stdout.decode('utf-8', 'replace') if a[0] not in ('seal', 'wrap', 'give') else ''
        r.why = r.stderr.decode('utf-8', 'replace')
        ALL_CODES.update(b.codes)
        return r


ALL_CODES = set()


def key():
    return subprocess.run(['openssl', 'genpkey', '-algorithm', 'RSA', '-pkeyopt', 'rsa_keygen_bits:2048'],
                          check=True, capture_output=True).stdout


def key_id(pem):
    der = subprocess.run(['openssl', 'pkey', '-pubout', '-outform', 'DER'], input=pem, check=True, capture_output=True).stdout
    return hashlib.sha256(der).hexdigest()


class Record:
    """what a place of the slot holds, read here on its own"""

    def __init__(self, b):
        assert b.startswith(MAGIC)
        self.size, self.parent = struct.unpack('>HH', b[16:20])
        self.name, r = un2(b[20:])
        self.id, self.pcr11, r = r[:32], r[32:64], r[64:]
        self.wraps = []
        for _ in range(2):
            at = len(b) - len(r)
            priv, rest = un2(r[64:])
            self.wraps.append((r[:32], r[32:64], priv, at))
            r = rest
        self.key, r = un2(r)
        self.end = len(b) - len(r) + 32

    def blob(self, i):
        """the object as another program would give it to the TPM"""
        pcr7, unique, priv, _ = self.wraps[i]
        pol = hashlib.sha256(b'\0' * 32 + P('>I', 0x17F) + tpm_lab.select(7, 11) + hashlib.sha256(pcr7 + self.pcr11).digest()).digest()
        pub = P('>HHI', 8, 0x0B, 0x492) + b2(pol) + P('>H', 0x10) + b2(unique)
        return b2(priv) + b2(pub)


def slot_of(first, second=b''):
    return (LINE + first).ljust(2048, b'\n') + second.ljust(2048, b'\n')


class Case:
    """a TPM in a folder of its own, and the slot of a drive"""

    def __init__(self, name, tool, banks='sha256'):
        self.d = os.path.join(W, name)
        shutil.rmtree(self.d, ignore_errors=True)
        os.makedirs(self.d)
        self.t = Tpm(self.d + '/tpm', banks)
        self.tool = tool
        self.slot = self.d + '/slot'
        self.out = self.d + '/out'

    def write(self, b):
        with open(self.slot, 'wb') as f:
            f.write(b)

    def seal(self, pem, *a, **k):
        return self.tool(self.t, 'seal', key_id(pem), *a, inp=pem, **k)

    def open(self, **k):
        """(what it gave as a slot in the clear, or None; the run)"""
        if os.path.exists(self.out):
            os.unlink(self.out)
        r = self.tool(self.t, 'open', self.slot, self.out, **k)
        if not os.path.exists(self.out):
            return None, r
        with open(self.out, 'rb') as f:
            b = f.read()
        os.unlink(self.out)
        return b, r

    def close(self, **k):
        return self.tool(self.t, 'close', self.slot, **k)

    def given(self, pem):
        got, r = self.open()
        return got == slot_of(pem) and r.returncode == 0 and r.said == 'first given\n'

    def start(self, events=THIS):
        self.t.stop()
        self.t.start(events)


def not_given(got, r, code):
    return got is None and r.returncode == 1 and r.said.startswith('first not given ' + code + ': ')


# ---- in what starts the TPM gives the key

def case_starts(tool):
    c = Case('starts', tool)
    pem = key()
    c.start()
    seen = c.t.all()
    r = c.seal(pem)
    check(r.returncode == 0 and r.stdout.startswith(MAGIC) and b'PRIVATE KEY' not in r.stdout, 'a key is kept', r.why)
    if r.returncode:
        return c.t.stop()
    rec = Record(r.stdout)
    c.write(slot_of(r.stdout))
    check(len(r.stdout) == rec.size == rec.end <= 2024 and rec.id.hex() == key_id(pem), 'it fits in its place of the slot, and says whose it is',
          (len(r.stdout), rec.size, rec.end))
    check(c.given(pem), 'the start that keeps it is given it')
    c.start()
    check(c.given(pem), 'the next start is given it, the same byte for byte')
    r = c.tool(c.t, 'pcr')
    check(r.said.strip() == c.t.pcr(7).hex(), 'PCR 7 is said as it is', r.said)
    r = c.close()
    check(r.returncode == 0 and r.said == 'given\n', 'the init closes it, and says that this start is given the key', r.said + r.why)
    got, r = c.open()
    check(not_given(got, r, 'closed'), 'closed: it is not given in the same start', r.said + r.why)
    check(0x15E not in r.codes and 0x157 not in r.codes, 'closed: the TPM is not even asked')
    try:
        k = c.t.primary()
        c.t.unseal(k, rec.blob(0), 7, 11)
        refused = 'given'
    except Refused as e:
        refused = str(e)
    c.t.flush(k)
    check(refused.startswith('0x15e: 0x99d'), 'closed: root of the system, asking by itself, is refused by the TPM', refused)
    c.start()
    k = c.t.primary()
    check(b'\0' * 32 != c.t.unseal(k, rec.blob(0), 7, 11), 'the same request before it is closed is answered (what the check above looks at)')
    c.t.flush(k)
    for what, events in (('the list of what is not allowed (dbx) is another', (ON[0], (7, b'dbx of November'), K1)),
                         ('Secure Boot is off', ((7, b'Secure Boot off'),)),
                         ('another key signed what starts', ON + (K2,))):
        c.start(events)
        got, r = c.open()
        check(not_given(got, r, 'start'), what + ': it is not given', r.said + r.why)
        check(0x15E not in r.codes, what + ': nothing is asked that is refused')
        r = c.close()
        check(r.returncode == 0 and r.said.startswith('not given start: '), what + ': and the close says so', r.said)
    refusals = 0
    for _ in range(41):
        k = c.t.primary()
        try:
            c.t.unseal(k, rec.blob(0), 7, 11)
        except Refused:
            refusals += 1
        c.t.flush(k)
    check(refusals == 41 and c.t.properties()[0x20E] == 0, '41 refusals by the TPM count as no failed try', refusals)
    c.start()
    check(c.given(pem), 'after 41 refusals it is given')
    check(c.t.all() == seen, 'and everything that can be seen of the TPM is as before all of it')
    # the TPM of another computer, and this one after a clear
    d = Case('starts-other', tool)
    d.start()
    d.write(slot_of(open(c.slot, 'rb').read()[24:2048].rstrip(b'\n')))
    got, r = d.open()
    check(not_given(got, r, 'other'), 'the TPM of another computer: it is not given', r.said)
    check(0x157 not in r.codes, 'the TPM of another computer: it is told apart by its name, nothing is loaded')
    d.t.stop()
    c.t.cmd(0x126, P('>I', LOCKOUT), b'', [(PW, b'')])
    got, r = c.open()
    check(not_given(got, r, 'other'), 'the TPM was cleared: it is not given', r.said)
    c.t.stop()


# ---- a new key: wrapped for the start that makes it, and for the ones that it signs

def case_two(tool):
    c = Case('two', tool)
    old, new = key(), key()
    c.start(ON + (K2,))
    later = c.t.pcr(7).hex()
    c.start()
    r = c.seal(new, later)
    if r.returncode:
        check(False, 'a new key is wrapped twice', r.why)
        return c.t.stop()
    rec = Record(r.stdout)
    check(len(r.stdout) <= 2024, 'a new key wrapped twice fits', len(r.stdout))
    c.write(slot_of(old, r.stdout))
    got, r = c.open()
    check(got == slot_of(old, new) and r.said == 'second given\n', 'with the key of before in the clear, the new one is given next to it', r.said)
    c.write(slot_of(open(c.slot, 'rb').read()[2048:].rstrip(b'\n')))
    whole = open(c.slot, 'rb').read()
    r = c.close()
    check(r.said == 'given\n' and open(c.slot, 'rb').read() == whole, 'in a start of the key of before nothing is written over', r.said)
    c.start(ON + (K2,))
    check(c.given(new), 'the first start that the new key signs is given it')
    r = c.close()
    tidied = open(c.slot, 'rb').read()
    at = 24 + rec.wraps[0][3]
    end = 24 + rec.wraps[1][3]
    check(r.said == 'given\ntidied\n' and tidied[:at] == whole[:at] and tidied[end:] == whole[end:], 'and then the first wrapping goes', r.said)
    check(not tidied[at:at + 64].strip(b'\0') and not tidied[at + 66:end].strip(b'\0'), 'all of it written over')
    c.start(ON + (K2,))
    check(c.given(new), 'the next one is given it')
    r = c.close()
    check(r.said == 'given\n' and open(c.slot, 'rb').read() == tidied, 'and nothing more is written')
    c.start()
    got, r = c.open()
    check(not_given(got, r, 'start'), 'a start of the key of before is given it no more', r.said)
    # the power cut in the middle of that write: a disk keeps its sectors of 512 bytes whole, in any order
    c.start(ON + (K2,))
    good = 0
    for mask in range(1 << 4):
        c.write(b''.join((tidied if n < 4 and mask >> n & 1 else whole)[512 * n:512 * n + 512] for n in range(8)))
        good += c.given(new)
    check(good == 16, 'the power cut while it is written over: the key is given all the same', good)
    c.t.stop()


# ---- the TPM is of the computer: what other systems keep in it

def windows(t):
    """as Windows leaves it: the storage root key, a password of the owner that nobody knows, BitLocker, Hello"""
    k = t.primary(SRK_RSA)
    t.keep(k, 0x81000001)
    t.flush(k)
    s = t.primary(SIGN_ECC)
    t.keep(s, 0x81010001)
    t.flush(s)
    t.index(0x01C90000, b'an index of theirs')
    mine = {'volume': t.seal(0x81000001, b'the volume key of BitLocker', 7, 11), 'pin': t.seal(0x81000001, b'behind a PIN', attrs=0x52, auth=b'1234')}
    try:
        t.unseal(0x81000001, mine['pin'], auth=b'4321')
    except Refused:
        pass
    t.password(LOCKOUT, os.urandom(20))
    t.password(OWNER, os.urandom(20))
    return mine


def windows_opens(t, mine):
    return t.unseal(0x81000001, mine['volume'], 7, 11) == b'the volume key of BitLocker' and \
        t.unseal(0x81000001, mine['pin'], auth=b'1234') == b'behind a PIN'


def linux(t):
    """another Linux: the storage root key of the TCG, a volume with PCR 7, an index that counts"""
    k = t.primary()
    t.keep(k, 0x81000001)
    t.flush(k)
    t.index(0x01800001, b'how far back it goes')
    return {'volume': t.seal(0x81000001, b'the volume key of LUKS', 7), 'phrase': t.seal(0x81000001, b'a phrase', attrs=0x52, auth=b'x')}


def linux_opens(t, mine):
    return t.unseal(0x81000001, mine['volume'], 7) == b'the volume key of LUKS' and \
        t.unseal(0x81000001, mine['phrase'], auth=b'x') == b'a phrase'


def nobody(t):
    return {}


def case_neighbours(tool):
    for who, setup, opens in (('Windows', windows, windows_opens), ('another Linux', linux, linux_opens), ('nobody', nobody, None)):
        c = Case('with-' + who.split()[-1].lower(), tool)
        pem = key()
        c.start()
        mine = setup(c.t)
        c.start()
        seen = c.t.all()
        tries = c.t.properties()[0x20E]
        check(who != 'Windows' or tries == 1, who + ': its count of failed tries is not zero to begin with' if who == 'Windows' else who + ': it is there', tries)
        steps = []

        def same(what):
            now = c.t.all()
            if now != seen:
                steps.append((what, [(k, seen.get(k), now.get(k)) for k in set(seen) | set(now) if seen.get(k) != now.get(k)]))
        r = c.seal(pem, 'ab' * 32)
        check(r.returncode == 0, who + ': the key is kept in it', r.why)
        if r.returncode:
            c.t.stop()
            continue
        check(Record(r.stdout).parent == (1 if mine else 2), who + ': under ' + ('the root key that is there' if mine else 'a key made again each time'))
        same('kept')
        c.write(slot_of(r.stdout))
        c.start()
        same('the next start')
        check(c.given(pem), who + ': the next start is given it')
        same('given')
        c.close()
        same('closed')
        c.open()
        same('asked for once it is closed')
        c.start(ON + (K2,))
        c.open()
        same('not given')
        c.close()
        # (and the slot emptied: nothing has to be taken away from the TPM)
        c.start()
        same('in the next start')
        check(not steps, who + ': everything that can be seen of the TPM is the same after each step', steps)
        if opens:
            check(opens(c.t, mine), who + ': what it keeps opens as before')
        c.t.stop()
        # what the TPM itself writes when it is turned off, all of it: its clock and the state of its random numbers are others
        # after every start, so what else changes is told from four starts of the same TPM that only ask it for some of those
        files = []
        for n in range(5):
            shutil.copytree(c.d + '/tpm', c.d + '/copy')
            u = Tpm(c.d + '/copy')
            u.start(THIS)
            if n == 0:
                for a in (('seal', key_id(pem)), ('open', c.slot, c.out), ('close', c.slot)):
                    r = c.tool(u, *a, inp=pem)
                    check(r.returncode == 0, who + ': a start that does all of it (%s)' % a[0], r.why)
                u.unload()
            for _ in range(n):
                u.cmd(0x17B, b'', P('>H', 16))
            # Four short control boots often take exactly the same
            # number of milliseconds. Let one clock tick past 256 ms
            # so the reference boots can reveal both timer bytes.
            if n == 4:
                time.sleep(0.32)
            u.stop()
            with open(c.d + '/copy/tpm2-00.permall', 'rb') as f:
                files.append(f.read())
            shutil.rmtree(c.d + '/copy')
        own = [i for i, x in enumerate(zip(*files[1:])) if len(set(x)) > 1]
        diff = [i for i, x in enumerate(zip(files[0], files[1])) if x[0] != x[1]]
        near = set().union(*(range(i - 3, i + 4) for i in own))
        check(len(set(map(len, files))) == 1 and own and set(diff) <= near and len(near) < 200,
              who + ': what the TPM writes down when it is turned off is that of a start that keeps nothing in it',
              (set(map(len, files)), own[:3], own[-3:], sorted(set(diff) - near)))


# ---- a TPM that cannot be used

def case_none(tool):
    """what the kernel found when it looked for it: `gate`, `tpmrm0` and `TPM2`, in the folder of the test"""
    c = Case('none', tool)
    c.t.start()
    r = c.seal(key())
    c.write(slot_of(r.stdout))
    c.t.stop()
    for what, gate, table, why in (('no TPM', 'open', False, 'none'), ('a TPM that did not answer when it was looked for', 'open', True, 'slow'),
                                   ('it is closed already', 'closed', True, 'closed'), ('a kernel without the way to it', None, True, 'none')):
        for f, there, text in (('gate', gate, gate), ('TPM2', table, '')):
            if os.path.exists(c.d + '/' + f):
                os.unlink(c.d + '/' + f)
            if there:
                with open(c.d + '/' + f, 'w') as g:
                    g.write(text + '\n')
        r = subprocess.run([tool.prog, 'open', c.slot, c.out], capture_output=True, text=True, cwd=c.d, timeout=60,
                           env={'ASAN_OPTIONS': 'detect_leaks=0:exitcode=99'})
        check(r.returncode == 1 and not os.path.exists(c.out) and (r.stdout + r.stderr).count(why + ': ') == 1, what + ': it is said as what it is',
              (r.returncode, r.stdout, r.stderr))


def case_unfit(tool):
    c = Case('sha1', tool, banks='sha1')
    c.t.start(())
    r = c.seal(key())
    check(r.returncode == 1 and 'unfit' in r.why and not r.stdout, 'a TPM without PCRs of SHA-256: said, and nothing kept', r.why)
    c.t.stop()
    c = Case('no-root', tool)
    c.start()
    c.t.password(OWNER, b'known to nobody')
    seen = c.t.all()
    r = c.seal(key())
    check(r.returncode == 1 and 'unfit' in r.why and not r.stdout, 'a password of the owner and no root key: said, and nothing kept', r.why)
    check(0x131 not in r.codes and c.t.all() == seen, 'a password of the owner and no root key: nothing is tried with a wrong one', r.codes)
    c.t.stop()
    # an object at 0x81000001 that is not a root key anyone may use: the one made again each time
    c = Case('odd-root', tool)
    c.start()
    k = c.t.primary(SIGN_ECC)
    c.t.keep(k, 0x81000001)
    c.t.flush(k)
    r = c.seal(key())
    check(r.returncode == 0 and Record(r.stdout).parent == 2, 'an object of another kind where the root key goes: it is not used', r.why)
    c.t.stop()


# ---- a TPM that is busy, slow or wrong, at each thing that it is asked

def wrongs():
    """name, what is done with the answer"""
    yield 'an error', lambda r: P('>HII', 0x8001, 10, 0x101)
    yield 'a refusal', lambda r: P('>HII', 0x8001, 10, 0x9A2)
    yield 'half an answer', lambda r: r[:len(r) // 2]
    yield 'nothing in it', lambda r: b'\0'
    yield 'only its head', lambda r: P('>HII', 0x8001, 10, 0)
    yield 'lengths of ff', lambda r: r[:10] + b'\xff' * (len(r) - 10)
    yield 'zeros', lambda r: r[:10] + b'\0' * (len(r) - 10)
    yield 'noise', lambda r: r[:10] + hashlib.shake_128(r).digest(len(r) - 10)
    yield 'one bit', lambda r: r[:-1] + bytes([r[-1] ^ 1])


def case_wrong(tool):
    c = Case('wrong', tool)
    pem = key()
    c.start()
    r = c.seal(pem, 'ab' * 32)
    if r.returncode:
        check(False, 'a key to begin with', r.why)
        return c.t.stop()
    c.write(slot_of(r.stdout))
    seen = c.t.all()
    n = {'seal': len(r.codes), 'open': len(c.open()[1].codes)}
    crashed, gave, kept = [], [], []
    for name, wrong in wrongs():
        for at in range(1, n['open'] + 1):
            got, r = c.open(change=lambda i, code, a: wrong(a) if i == at else a)
            if r.returncode not in (0, 1) or (r.returncode == 1 and not r.said.startswith('first not given ')):
                crashed.append((name, at, r.returncode, r.said, r.why[-300:]))
            if got is not None and got != slot_of(pem):
                gave.append((name, at))
        for at in range(1, n['seal'] + 1):
            r = c.seal(pem, change=lambda i, code, a: wrong(a) if i == at else a)
            if r.returncode not in (0, 1) or (r.returncode == 1 and (r.stdout or 'hades-tpm: ' not in r.why)):
                crashed.append((name, 'seal', at, r.returncode, r.why[-300:]))
            if r.returncode == 0:
                c.write(slot_of(r.stdout))
                if not c.given(pem):
                    kept.append((name, at))
    check(not crashed, 'whatever is wrong in an answer, it says why and ends', crashed[:3])
    check(not gave, 'whatever is wrong in an answer, what is given is the key or nothing', gave[:3])
    check(not kept, 'whatever is wrong in an answer, nothing is kept that does not open', kept[:3])
    c.start()
    check({k: v for k, v in c.t.all().items()} == seen, 'and the TPM is as it was')
    c.write(slot_of(c.seal(pem).stdout))
    got, r = c.open(busy=lambda i, code: P('>HII', 0x8001, 10, 0x922) if i % 2 else None)
    check(got == slot_of(pem), 'a TPM that is busy is asked again', r.said)
    got, r = c.open(busy=lambda i, code: P('>HII', 0x8001, 10, 0x90A))
    check(not_given(got, r, 'slow') and r.took < 6, 'a TPM that is busy for ever: the start goes on', (r.said, r.took))
    for at in (1, 4):
        got, r = c.open(change=lambda i, code, a: None if i >= at else a)
        c.t.unload()
        check(not_given(got, r, 'slow') and r.took < 6, 'a TPM that does not answer (from the %d. thing on): the start goes on' % at, (r.said, r.took))

    def longer(i, code, a):
        if code != 0x15E:
            return a
        a = a[:10] + P('>IH', 2 + 40, 40) + a[16:48] + b'\0' * 8 + a[48:]
        return a[:2] + P('>I', len(a)) + a[6:]
    got, r = c.open(change=longer)
    check(got is None and r.returncode == 1, 'a secret that is longer than it can be is not taken', r.said)
    r = c.close(change=lambda i, code, a: None)
    check(r.returncode == 1 and r.said.startswith('not given slow: ') and r.took < 6, 'nor when it is closed', (r.said, r.took))
    r = c.seal(pem, change=lambda i, code, a: None if i > 5 else a)
    check(r.returncode == 1 and 'slow' in r.why and not r.stdout, 'nor when a key is to be kept: nothing is', r.why)
    c.t.stop()


# ---- what is on the drive

def case_drive(tool):
    c = Case('drive', tool)
    pem = key()
    c.start()
    r = c.seal(pem)
    if r.returncode:
        check(False, 'a key to begin with', r.why)
        return c.t.stop()
    whole = slot_of(r.stdout)
    wrong, crash = [], []
    for at in list(range(24, 24 + len(r.stdout), 37)) + list(range(24 + 16, 24 + 60)):
        c.write(whole[:at] + bytes([whole[at] ^ 0x41]) + whole[at + 1:])
        got, x = c.open()
        if got is not None and got != slot_of(pem):
            wrong.append(at)
        if x.returncode not in (0, 1):
            crash.append((at, x.why[-300:]))
    check(not wrong, 'a byte of it changed: the key or nothing', wrong)
    check(not crash, 'a byte of it changed: it says why and ends', crash[:2])
    rec = Record(r.stdout)
    c.write(whole[:24 + rec.end - 60] + b'\0\0' + whole[24 + rec.end - 58:])
    got, x = c.open()
    check(not_given(got, x, 'damaged'), 'the encrypted key changed: it is said to be damaged', x.said)
    c.write(whole[:4000])
    got, x = c.open()
    check(got is None and x.returncode == 1 and not x.codes, 'a slot cut short is not one, and the TPM is not asked', x.why)
    c.write(slot_of(pem))
    got, x = c.open()
    check(got is None and x.returncode == 1 and not x.codes and not x.said, 'a key in the clear: the TPM has no part in it', x.said)
    os.unlink(c.slot)
    os.symlink(c.d + '/elsewhere', c.slot)
    with open(c.d + '/elsewhere', 'wb') as f:
        f.write(whole)
    got, x = c.open()
    check(got is None, 'a link in the place of the slot is not followed')
    os.unlink(c.slot)
    r = c.close()
    check(r.returncode == 0 and r.said == '', 'no slot: it is closed all the same', r.said + r.why)
    c.start()
    for what, b in (('a line longer', pem.replace(b'\n', b'', 2)), ('no key', b'nothing'), ('empty', b''), ('text before it', b'x\n' + pem)):
        r = c.tool(c.t, 'seal', 'ab' * 32, inp=b)
        check(r.returncode == 1 and not r.stdout and not r.codes, 'a key that openssl did not write so (%s) is not kept' % what, r.why)
    check(c.tool(c.t, 'seal', 'xyz', inp=pem).returncode == 2, 'and who it is of has to be said')
    c.t.stop()


# ---- the secret of a storage that a person encrypted (hades-crypt keeps its record in the header of the storage)

def case_storage(tool):
    c = Case('storage', tool)
    secret, one, two = os.urandom(32), 'ab' * 32, 'cd' * 32
    c.start()
    seen = c.t.all()
    r = c.tool(c.t, 'wrap', one, inp=secret)
    record = r.stdout
    check(r.returncode == 0 and re.fullmatch(rb'[0-9a-f]{600,1800}\n', record) and secret.hex().encode() not in record,
          'the secret of a storage is kept: one line, without it in the clear', (len(record), r.why))

    def give(who=one, what=record, **k):
        r = c.tool(c.t, 'give', who, inp=what, **k)
        return r.stdout if r.returncode == 0 else r.why.replace('hades-tpm: ', '').split(':')[0] if not r.stdout else 'something, and an error'
    check(give() == secret, 'the start that keeps it is given it')
    c.start()
    check(give() == secret and give(what=record.strip()) == secret, 'the next one too, the same byte for byte')
    check(give(two) == 'damaged', 'the record of another storage is not given for this one', give(two))
    check(c.close().returncode == 0 and give() == 'closed', 'closed: it is not given in the same start')
    c.start((ON[0], (7, b'dbx of November'), K1))
    check(give() == 'start', 'a start of another kind: it is not given')
    c.start()
    bad = {}
    for what, b in (('nothing', b''), ('half of it', record[:len(record) // 2]), ('a digit less', record[:-2]), ('text', b'x' + record[1:]),
                    ('too long', record.strip() * 3), ('a line more', record + b'00\n')):
        bad[what] = give(what=b)
    check(set(bad.values()) == {'damaged'}, 'a record that is not whole is not given, and it is said', bad)
    wrong = []
    b = bytes.fromhex(record.decode())
    for at in range(0, len(b), 23):
        got = give(what=(b[:at] + bytes([b[at] ^ 0x41]) + b[at + 1:]).hex().encode())
        if isinstance(got, bytes) and got != secret or got == 'something, and an error':
            wrong.append(at)
    check(not wrong, 'a byte of it changed: the secret or nothing', wrong)
    for what, x in (('31 bytes', secret[:31]), ('33', secret + b'x'), ('none', b'')):
        r = c.tool(c.t, 'wrap', one, inp=x)
        check(r.returncode == 1 and not r.stdout and not r.codes, 'a secret of %s is not one' % what, r.why)
    check(c.tool(c.t, 'wrap', 'xyz', inp=secret).returncode == 2 and c.tool(c.t, 'give', 'xyz', inp=record).returncode == 2, 'whose it is has to be said')
    c.start()
    check(c.t.all() == seen, 'and everything that can be seen of the TPM is as before all of it')
    d = Case('storage-other', tool)
    d.start()
    r = d.tool(d.t, 'give', one, inp=record)
    check(r.returncode == 1 and r.why.startswith('hades-tpm: other') and not r.stdout, 'the TPM of another computer does not give it', r.why)
    d.t.stop()
    c.t.stop()


CASES = [case_starts, case_two, case_neighbours, case_none, case_unfit, case_wrong, case_drive, case_storage]


def kernel_list():
    """the commands that the kernel sends for a program (security/hades/tpm.c)"""
    text = open(PATCH, encoding='utf-8').read()
    body = re.search(r'allowed\[\] = \{\n(.*?)\n\+\};', text, re.S)
    return {int(x, 16) for x in re.findall(r'^\+\t(0x[0-9a-f]+),', body.group(1), re.M)} if body else set()


def run(tool, cases):
    for c in cases:
        try:
            c(tool)
        except (Refused, OSError, AssertionError, struct.error, subprocess.TimeoutExpired) as e:
            check(False, '%s went on to its end' % c.__name__, '%s: %s' % (type(e).__name__, e))


def main():
    global fails, oks
    os.makedirs(W, exist_ok=True)
    text = open(SRC, encoding='utf-8').read()
    if not ONLY:
        ok, why = build(SRC, W + '/hades-tpm')
        check(ok, 'it compiles', why)
        if ok:
            run(Tool(W + '/hades-tpm'), CASES)
        allowed = kernel_list()
        check(ALL_CODES and ALL_CODES <= allowed, 'everything that it asks of the TPM is in the list of the kernel',
              [hex(c) for c in ALL_CODES - allowed])
        # (what clears it, changes who owns it or a password, keeps something in it, or touches its count of tries)
        never = {0x120, 0x121, 0x122, 0x124, 0x125, 0x126, 0x127, 0x128, 0x129, 0x12A, 0x12B, 0x12C, 0x12D, 0x12E, 0x12F, 0x130, 0x132,
                 0x134, 0x135, 0x136, 0x137, 0x138, 0x139, 0x13A, 0x13B, 0x140, 0x144, 0x145, 0x150, 0x11F}
        check(allowed and not allowed & never, 'and that list has nothing that stays in the TPM', [hex(c) for c in allowed & never])
    good, bad = oks, list(fails)
    for name, what, old, new in MUTANTS:
        if ONLY and name not in ONLY:
            continue
        if text.count(old) != 1:
            print('MUTATION', name, 'does not apply:', what)
            bad.append(name)
            continue
        with open(W + '/mutant.c', 'w', encoding='utf-8') as f:
            f.write(text.replace(old, new))
        fails, oks = [], 0
        ok, why = build(W + '/mutant.c', W + '/hades-tpm.' + name, '-Wno-unused-variable', '-Wno-unused-parameter', '-Wno-unused-but-set-variable')
        if not ok:
            print('MUTATION', name, 'does not compile:', why[-400:])
            bad.append(name)
            continue
        out = sys.stdout
        sys.stdout = open(W + '/mutant.log', 'w')
        try:
            for c in CASES:
                run(Tool(W + '/hades-tpm.' + name), [c])
                if fails:
                    break
        finally:
            sys.stdout.close()
            sys.stdout = out
        if fails:
            print('mutation', name, 'caught (%s): %s' % (what, fails[0]))
        else:
            print('MUTATION', name, 'was not caught:', what)
            bad.append(name)
        sys.stdout.flush()
    # (none of its TPMs stays behind, also where a check stopped before it stopped its own)
    subprocess.run(['pkill', '-KILL', '-f', 'tpmstate dir=' + W + '/'], check=False)
    print('ALL PASSED: %d checks' % good if not bad else 'FAILED: %d: %s' % (len(bad), '; '.join(bad)[:800]))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
