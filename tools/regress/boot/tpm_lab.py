# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# A TPM 2.0 of software (swtpm) for the tests of tools/regress/boot: started and stopped as a computer does it, what the
# firmware puts in its PCRs, what other systems keep in it, and everything that can be seen of it, to compare. And what goes
# between a program and it: recorded, slow, or wrong.
import hashlib, os, socket, struct, subprocess, threading, time

P = struct.pack
OWNER, NULL, PW, ENDORSEMENT, PLATFORM, LOCKOUT = 0x40000001, 0x40000007, 0x40000009, 0x4000000B, 0x4000000C, 0x4000000A
SHA256 = 0x000B


def b2(b):
    return P('>H', len(b)) + b


def un2(r):
    n = struct.unpack('>H', r[:2])[0]
    return r[2:2 + n], r[2 + n:]


# the templates of a storage root key: the one of the TCG for ECC P-256 and for RSA 2048 (what Windows makes)
SRK_ECC = P('>HHI', 0x0023, SHA256, 0x00030472) + b2(b'') + P('>HHHHHH', 6, 128, 0x43, 0x10, 3, 0x10) + \
    b2(b'\0' * 32) + b2(b'\0' * 32)
SRK_RSA = P('>HHI', 0x0001, SHA256, 0x00030472) + b2(b'') + P('>HHHHHI', 6, 128, 0x43, 0x10, 2048, 0) + b2(b'\0' * 256)
SIGN_ECC = P('>HHI', 0x0023, SHA256, 0x00040072) + b2(b'') + P('>HHHHH', 0x10, 0x18, SHA256, 3, 0x10) + b2(b'') + b2(b'')


class Refused(Exception):
    pass


def select(*pcrs, bank=SHA256):
    return P('>IHB', 1, bank, 3) + bytes(sum(1 << (x & 7) for x in pcrs if x >> 3 == i) for i in range(3))


class Tpm:
    """one TPM, kept in the folder `state`"""

    def __init__(self, state, banks='sha256'):
        self.state = state
        self.p = None
        if not os.path.isdir(state):
            os.makedirs(state)
            subprocess.run(['swtpm_setup', '--tpm2', '--tpmstate', state, '--pcr-banks', banks, '--overwrite'],
                           check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    def start(self, events=((7, b'Secure Boot on'), (7, b'the key of the computer')), platform_auth=None):
        """the computer starts: `events`, what the firmware and shim add to the PCRs"""
        self.sock = self.state + '.sock'
        if os.path.exists(self.sock):
            os.unlink(self.sock)
        # (the path of a socket has room for 107 bytes, and the folder of a test may be deeper: each side gives it from there)
        there, name = os.path.split(os.path.abspath(self.sock))
        self.p = subprocess.Popen(['swtpm', 'socket', '--tpm2', '--tpmstate', 'dir=' + os.path.abspath(self.state), '--server',
                                   'type=unixio,path=' + name, '--flags', 'not-need-init,startup-clear'],
                                  cwd=there, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        folder = os.open(there, os.O_PATH | os.O_DIRECTORY)
        # (a computer that is busy takes its time to start it; one that ended, or that never listens, is said as what it is)
        late = time.monotonic() + 120
        while True:
            self.s = socket.socket(socket.AF_UNIX)
            try:
                self.s.connect('/proc/self/fd/%d/%s' % (folder, name))
                break
            except OSError as e:
                self.s.close()
                if self.p.poll() is not None or time.monotonic() > late:
                    raise RuntimeError('swtpm does not listen (%s; its exit: %s)' % (e, self.p.poll())) from None
                time.sleep(0.05)
        os.close(folder)
        for pcr, data in events:
            self.extend(pcr, data)
        # (as firmware does: nobody after it has the platform hierarchy)
        self.cmd(0x121, P('>I', PLATFORM), P('>IB', PLATFORM, 0), [(PW, b'')])

    def stop(self, orderly=True):
        if self.p is None:
            return
        if orderly:
            self.cmd(0x145, b'', P('>H', 0))
        # (what it keeps is in its file once it has answered; asked to end, it may not see it while it waits for somebody)
        self.p.kill()
        self.p.wait()
        self.s.close()
        self.p = None

    def raw(self, m):
        self.s.sendall(m)
        r = self.s.recv(8192)
        while len(r) >= 6 and len(r) < struct.unpack('>I', r[2:6])[0]:
            r += self.s.recv(8192)
        return r

    def cmd(self, cc, handles=b'', params=b'', auths=None):
        a = b''
        if auths is not None:
            for h, pw in auths:
                a += P('>I', h) + b2(b'') + b'\x01' + b2(pw)
            a = P('>I', len(a)) + a
        body = handles + a + params
        r = self.raw(P('>HII', 0x8001 if auths is None else 0x8002, 10 + len(body), cc) + body)
        rc = struct.unpack('>I', r[6:10])[0]
        if rc:
            raise Refused('%#x: %#x' % (cc, rc))
        return r[10:]

    # ---- what a system does with it

    def extend(self, pcr, data):
        self.cmd(0x182, P('>I', pcr), P('>IH', 1, SHA256) + hashlib.sha256(data).digest(), [(PW, b'')])

    def pcr(self, n):
        r = self.cmd(0x17E, b'', select(n))
        return un2(r[4 + 4 + 2 + 1 + 3 + 4:])[0]

    def primary(self, template=SRK_ECC, hierarchy=OWNER, auth=b''):
        r = self.cmd(0x131, P('>I', hierarchy), b2(b2(b'') + b2(b'')) + b2(template) + b2(b'') + P('>I', 0), [(PW, auth)])
        return struct.unpack('>I', r[:4])[0]

    def flush(self, h):
        self.cmd(0x165, b'', P('>I', h))

    def keep(self, h, at, auth=b''):
        self.cmd(0x120, P('>II', OWNER, h), P('>I', at), [(PW, auth)])

    def name(self, h):
        r = self.cmd(0x173, P('>I', h))
        return un2(un2(r)[1])[0]

    def session(self, kind=1):
        r = self.cmd(0x176, P('>II', NULL, NULL), b2(os.urandom(16)) + b2(b'') + bytes([kind]) + P('>HH', 0x10, SHA256))
        return struct.unpack('>I', r[:4])[0]

    def seal(self, parent, data, *pcrs, attrs=0x12, auth=b''):
        """an object of another system: its secret behind the PCRs, or behind a password"""
        pol = b''
        if pcrs:
            s = self.session(3)
            self.cmd(0x17F, P('>I', s), b2(b'') + select(*pcrs))
            pol = un2(self.cmd(0x189, P('>I', s)))[0]
            self.flush(s)
        pub = P('>HHI', 0x0008, SHA256, attrs) + b2(pol) + P('>H', 0x10) + b2(b'')
        r = self.cmd(0x153, P('>I', parent), b2(b2(auth) + b2(data)) + b2(pub) + b2(b'') + P('>I', 0), [(PW, b'')])[4:]
        prv, r = un2(r)
        return b2(prv) + b2(un2(r)[0])

    def unseal(self, parent, blob, *pcrs, auth=b''):
        h = struct.unpack('>I', self.cmd(0x157, P('>I', parent), blob, [(PW, b'')])[:4])[0]
        s = None
        try:
            if pcrs:
                s = self.session()
                self.cmd(0x17F, P('>I', s), b2(b'') + select(*pcrs))
            r = self.cmd(0x15E, P('>I', h), b'', [(s or PW, auth)])
            return un2(r[4:])[0]
        finally:
            self.flush(h)
            if s:
                self.flush(s)

    def index(self, at, data, attrs=0x00040004 | 1 << 25):
        """an NV index of another system (written with the password of the owner, read with that of the index)"""
        pub = P('>IHI', at, SHA256, attrs) + b2(b'') + P('>H', len(data))
        self.cmd(0x12A, P('>I', OWNER), b2(b'') + b2(pub), [(PW, b'')])
        self.cmd(0x137, P('>II', at, at), b2(data) + P('>H', 0), [(PW, b'')])

    def password(self, hierarchy, new, old=b''):
        self.cmd(0x129, P('>I', hierarchy), b2(new), [(PW, old)])

    # ---- everything that can be seen of it

    def unload(self):
        """what programs left loaded: the kernel does this for each of them (/dev/tpmrm0)"""
        for h in self.handles(0x80000000) + self.handles(0x02000000):
            self.flush(h)

    def handles(self, first):
        r = self.cmd(0x17A, b'', P('>III', 1, first, 100))
        n = struct.unpack('>I', r[5:9])[0]
        return struct.unpack('>%dI' % n, r[9:9 + 4 * n])

    def properties(self):
        r = self.cmd(0x17A, b'', P('>III', 6, 0x200, 100))
        n = struct.unpack('>I', r[5:9])[0]
        return dict(struct.iter_unpack('>II', r[9:9 + 8 * n]))

    def all(self):
        """what is kept in it, by whom, and its count of failed tries: nothing of this may change"""
        out = {}
        for h in self.handles(0x81000000):
            out['object %#x' % h] = self.cmd(0x173, P('>I', h)).hex()
        for h in self.handles(0x01000000):
            pub = self.cmd(0x169, P('>I', h))
            size = struct.unpack('>H', un2(pub)[0][-2:])[0]
            out['index %#x' % h] = pub.hex()
            try:
                out['data of %#x' % h] = self.cmd(0x14E, P('>II', h, h), P('>HH', size, 0), [(PW, b'')]).hex()
            except Refused as e:
                out['data of %#x' % h] = str(e)
        out['left loaded'] = (self.handles(0x80000000), self.handles(0x02000000), self.handles(0x03000000))
        p = self.properties()
        # (0x200 TPM_PT_PERMANENT: who has a password, clear allowed, locked; 0x203 to 0x20B, room for objects and indexes; 0x20E to
        # 0x211: the failed tries, how many are allowed, and how long they last)
        out['flags'] = p[0x200]
        for k in (0x206, 0x207, 0x208, 0x20A, 0x20B, 0x20E, 0x20F, 0x210, 0x211):
            out['property %#x' % k] = p.get(k)
        for what, h in (('owner', OWNER), ('endorsement', ENDORSEMENT)):
            try:
                k = self.primary(SRK_ECC, h)
                out['seed of the ' + what] = self.name(k).hex()
                self.flush(k)
            except Refused as e:
                out['seed of the ' + what] = str(e)
        return out


class Between:
    """what goes from a program to the TPM: each command code is noted; `change(n, code, answer)` may give another answer, take
    its time, or give None (the TPM does not answer any more); `busy(n, code)` may answer in the place of the TPM, which is
    then not asked"""

    def __init__(self, tpm, change=None, busy=None):
        self.ours, self.fd = socket.socketpair(socket.AF_UNIX, socket.SOCK_SEQPACKET)
        self.tpm, self.change, self.busy, self.codes = tpm, change, busy, []
        self.t = threading.Thread(target=self.run, daemon=True)
        self.t.start()

    def run(self):
        while True:
            try:
                m = self.ours.recv(8192)
            except OSError:
                return
            if not m:
                return
            code = struct.unpack('>I', m[6:10])[0]
            self.codes.append(code)
            r = self.busy(len(self.codes), code) if self.busy else None
            r = r or self.tpm.raw(m)
            if self.change:
                r = self.change(len(self.codes), code, r)
            if r is None:
                continue
            try:
                self.ours.send(r)
            except OSError:
                return

    def close(self):
        self.fd.close()
        self.ours.close()
        self.t.join(5)
