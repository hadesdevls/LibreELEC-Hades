# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Test of the update channel between the published systems (1.2 to 1.3.2) and 2.0: the clients that they run
# (resources/lib/hades_update.py of the LibreELEC settings add-on, as each release built it) and the client of 2.0.
#   - a manifest of a 2.0 release, as the publication writes it (the manifest of 1.3.2 as it was published, its fields
#     in their order, with the release of 2.0.1 in it), signed by a key of the channel: each published client offers it
#     (decide), its init takes the file with the manifest kept next to it (check_kept with Secure Boot; check_update
#     without it, from 1.2.3), and the client of 2.0 offers it too. 2.0 adds files to a publication (the policy of the
#     root keys, the list of releases) and never a field to the manifest: the clients of 1.2.x refuse a field more;
#   - the manifest of 1.3.2 as it was published, with the keys of the tree: each published client takes it (1.3.2
#     itself: nothing newer);
#   - the highest manifest serial: what a published client kept is what the client of 2.0 starts from, and what the
#     client of 2.0 keeps is what a published client reads after going back to it.
# It runs with the Python of an image (pycryptodome): run-update.sh runs it inside the system tree of a build folder.
# Usage: python3 -I compat_test.py <the add-on of 2.0> <the clients: a folder of <version>/hades_update.py (or .pyc)>
#                                  <the published files of 1.3.2> <the keys of the tree (hades-1.pub, hades-2.pub)>
# Each check prints "ok: ..." or "FAIL: ..."; the last line is "ALL PASSED" or "FAILED: <n> checks".
import base64
import calendar
import hashlib
import importlib.machinery
import importlib.util
import json
import os
import shutil
import sys
import tempfile

from Crypto.Signature import eddsa

NEW, OLD, REF, KEYS = sys.argv[1:5]
FAILS = []
T = tempfile.mkdtemp(prefix='compat-', dir=os.environ.get('TMPDIR', '/storage'))


def check(name, cond, why=''):
    if cond:
        print(f'ok: {name}')
    else:
        FAILS.append(name)
        print(f'FAIL: {name}: {why}'[:2000])


def load(name, path):
    if not os.path.isfile(path) and os.path.isfile(path + 'c'):
        # (the compiled client of a published image, as its system carries it)
        path += 'c'
        spec = importlib.util.spec_from_loader(name, importlib.machinery.SourcelessFileLoader(name, path))
        m = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(m)
        return m
    spec = importlib.util.spec_from_file_location(name, path)
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


def test_key(letter):
    seed = hashlib.sha256(f'LibreELEC Hades update channel: test key {letter}'.encode()).digest()
    k = eddsa.import_private_key(seed)
    return k, k.public_key().export_key(format='DER')[-32:]


def serial_of(version):
    # (scripts/release-serial.sh of hades-update-channel, for MAJOR.MINOR[.PATCH])
    p = [int(x) for x in version.split('.')] + [0]
    return p[0] * 1000000 + p[1] * 10000 + p[2] * 100 + 99


def channel(name, serial, keys):
    d = os.path.join(T, name)
    os.makedirs(os.path.join(d, 'keys'))
    with open(os.path.join(d, 'channel.conf'), 'w') as f:
        f.write('URL=https://github.com/hadesdevls/LibreELEC-Hades/releases/latest/download/hades-manifest.json\n'
                'CHANNEL=stable\n')
    with open(os.path.join(d, 'release-serial'), 'w') as f:
        f.write(f'{serial}\n')
    for i, line in enumerate(keys, 1):
        with open(os.path.join(d, 'keys', f'hades-{i}.pub'), 'w') as f:
            f.write(line + '\n')
    return d


new = load('hades_update_20', os.path.join(NEW, 'resources/lib/hades_update.py'))
ref_m = open(os.path.join(REF, 'hades-manifest.json'), 'rb').read()
ref_s = open(os.path.join(REF, 'hades-manifest.json.sig'), 'rb').read()
real_keys = [open(os.path.join(KEYS, f'hades-{i}.pub')).read().strip().splitlines()[-1] for i in (1, 2)]
ka, kb = test_key('a'), test_key('b')
test_keys = [f'ed25519 {base64.b64encode(k[1]).decode()}' for k in (ka, kb)]
osr = os.path.join(T, 'os-release')
with open(osr, 'w') as f:
    f.write('DISTRO_ARCH="Generic.x86_64"\n')

# the manifest of 2.0.1, as the publication writes one: the published one of 1.3.2, the same fields in their order
body = b'the system of 2.0.1'
TAR = 'LibreELEC-Hades-2.0.1-Generic.x86_64.tar'
m = json.loads(ref_m)
m['serial'], m['issued'], m['expires'] = 2000199000, '2027-01-10T00:00:00Z', '2028-01-10T00:00:00Z'
m['release'].update(version='2.0.1', serial=2000199,
                    notes='https://github.com/hadesdevls/LibreELEC-Hades/releases/tag/v2.0.1')
m['release']['file'].update(name=TAR, url=f'https://github.com/hadesdevls/LibreELEC-Hades/releases/download/v2.0.1/{TAR}',
                            size=len(body), sha256=hashlib.sha256(body).hexdigest())
M201 = json.dumps(m, indent=1).encode() + (b'\n' if ref_m.endswith(b'\n') else b'')
check('fixture: the manifest of 2.0.1 has the fields of the published one, in their order',
      list(json.loads(M201)) == list(json.loads(ref_m)) and list(json.loads(M201)['release']) == list(
          json.loads(ref_m)['release']) and M201.count(b'\n') == ref_m.count(b'\n'))
S201 = json.dumps({'format': 'hades-update-signature-1', 'key': new.key_id(ka[1]), 'signature': base64.b64encode(
    eddsa.new(ka[0], 'rfc8032').sign(b'hades-update-manifest-1\n' + M201)).decode()}).encode()
mx = json.loads(M201)
mx['floor'] = 1030299
MX = json.dumps(mx, indent=1).encode() + b'\n'
SX = json.dumps({'format': 'hades-update-signature-1', 'key': new.key_id(ka[1]), 'signature': base64.b64encode(
    eddsa.new(ka[0], 'rfc8032').sign(b'hades-update-manifest-1\n' + MX)).decode()}).encode()
NOW = calendar.timegm((2027, 2, 1, 0, 0, 0))
NOW_132 = calendar.timegm((2026, 12, 5, 0, 0, 0))

versions = sorted((v for v in os.listdir(OLD) if os.path.isfile(os.path.join(OLD, v, 'hades_update.py'))
                   or os.path.isfile(os.path.join(OLD, v, 'hades_update.pyc'))),
                  key=serial_of)
check('the published clients are there', len(versions) >= 1, versions)
for v in versions:
    old = load(f'hades_update_{v.replace(".", "_")}', os.path.join(OLD, v, 'hades_update.py'))
    sv = serial_of(v)
    ch = old.read_channel(channel(f'ch-{v}', sv, test_keys))
    try:
        got = old.decide(M201, S201, ch, 'Generic.x86_64', NOW, True, 1030299000)[1]
    except Exception as e:
        got = repr(e)
    check(f'{v}: offers 2.0.1 from a manifest as 2.0 publishes it', got == old.OFFER, got)
    try:
        got = old.decide(MX, SX, ch, 'Generic.x86_64', NOW, True, 1030299000)[1]
    except old.ChannelError as e:
        got = None
    check(f'{v}: the same manifest with a field more (a floor), refused: what 2.0 must never publish', got is None, got)
    F = os.path.join(T, f'update-{v}')
    os.makedirs(F)
    with open(os.path.join(F, TAR), 'wb') as f:
        f.write(body)
    old.keep_proof(F, M201, S201)
    try:
        got = old.check_kept(F, os.path.join(F, TAR), os.path.join(T, f'ch-{v}'), osr)
    except Exception as e:
        got = repr(e)
    check(f'{v}: its init takes 2.0.1 with the manifest kept next to it (Secure Boot)', got == '2.0.1', got)
    if hasattr(old, 'check_update'):
        try:
            got = old.check_update(F, [os.path.join(F, TAR)], os.path.join(T, f'approval-{v}'),
                                   os.path.join(T, f'ch-{v}'), osr)
        except Exception as e:
            got = repr(e)
        check(f'{v}: its init takes 2.0.1 without Secure Boot', got == (old.SIGNED, '2.0.1'), got)
    rch = old.read_channel(channel(f'real-{v}', sv, real_keys))
    try:
        got = old.decide(ref_m, ref_s, rch, 'Generic.x86_64', NOW_132, True, 0)[1]
    except Exception as e:
        got = repr(e)
    want = old.CURRENT if sv >= 1030299 else old.OFFER
    check(f'{v}: the manifest of 1.3.2 as it was published, with the keys of the tree', got == want, got)
    # the highest manifest serial, both ways
    st = os.path.join(T, f'state-{v}', 'state.json')
    os.makedirs(os.path.dirname(st))
    old.remember(st, 'stable', 1030299000)
    check(f'{v}: what it kept, the client of 2.0 starts from',
          new.taken_serial(st, 'stable', os.path.join(T, f'trust-{v}')) == 1030299000)
    st2 = os.path.join(T, f'state2-{v}', 'state.json')
    new.keep_serial(st2, 'stable', 2000199000, os.path.join(T, f'trust2-{v}'))
    check(f'{v}: what the client of 2.0 kept, it reads after going back', old.stored_serial(st2, 'stable') == 2000199000)

# the client of 2.0, on the same manifest
nch = new.read_channel(channel('ch-2.0', 2000099, test_keys))
try:
    got = new.decide(M201, S201, nch, 'Generic.x86_64', NOW, True, 1030299000)[1]
except Exception as e:
    got = repr(e)
check('2.0: offers 2.0.1 from the same manifest', got == new.OFFER, got)

shutil.rmtree(T, ignore_errors=True)
print('ALL PASSED' if not FAILS else f'FAILED: {len(FAILS)} checks')
sys.exit(0 if not FAILS else 1)
