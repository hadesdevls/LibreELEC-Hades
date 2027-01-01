# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Test of the client of the update channel (resources/lib/hades_update.py of the LibreELEC settings add-on) on what 2.0
# adds to it: the policy of the root keys (taken, kept as a chain that holds together from the root keys of the image,
# rotated, never lowered, and its copy in the boot partition that the init keeps: anchor), the keys that it puts in
# place of the image's, the floor and the revoked releases, the signed list of releases and what it offers, the proofs kept next to a
# file, going back with the consent of the person at the screen (and the hold that keeps automatic updates from
# installing the release left again), what the init checks of the system of an update
# (check_incoming), the copy of the settings before an update (backup) and the manifest serial kept where no restore
# takes it back. Also, from the published channel: the manifest of 1.3.2 as it was published, signed by key 1, with the
# keys of the image and through a policy.
#
# It runs with the Python of an image (pycryptodome is there; the host has none): run-update.sh runs it inside the
# system tree of a build folder, with the work folder as /storage.
# Usage: python3 -I client_test.py <the add-on folder> <the folder of the published files of 1.3.2>
# Each check prints "ok: <name>" or "FAIL: <name>: <why>"; the last line is "ALL PASSED" or "FAILED: <n> checks".
# Exit 0 only when every check passes.
import base64
import hashlib
import importlib.util
import io
import json
import os
import shutil
import sys
import tarfile
import tempfile
import time

ADDON, REF = sys.argv[1], sys.argv[2]
spec = importlib.util.spec_from_file_location('hades_update', os.path.join(ADDON, 'resources/lib/hades_update.py'))
hu = importlib.util.module_from_spec(spec)
spec.loader.exec_module(hu)

from Crypto.Signature import eddsa

FAILS = []
T = tempfile.mkdtemp(prefix='hu-', dir=os.environ.get('TMPDIR', '/storage'))


def check(name, cond, why=''):
    if cond:
        print(f'ok: {name}')
    else:
        print(f'FAIL: {name}: {why}')
        FAILS.append(name)


def raises(name, kind, fn, *args, contains=None, **kw):
    try:
        got = fn(*args, **kw)
    except kind as e:
        if contains is not None and contains not in str(e):
            check(name, False, f'{kind.__name__} without {contains!r}: {e}')
        else:
            check(name, True)
        return
    except Exception as e:
        check(name, False, f'{type(e).__name__}: {e}')
        return
    check(name, False, f'no {kind.__name__}: {got!r}')


# the keys of the tests (never in an image: the package refuses them): a b c d e
def test_key(letter):
    seed = hashlib.sha256(f'LibreELEC Hades update channel: test key {letter}'.encode()).digest()
    k = eddsa.import_private_key(seed)
    raw = k.public_key().export_key(format='DER')[-32:]
    return k, raw


K = {c: test_key(c) for c in 'abcde'}


def kid(c):
    return hu.key_id(K[c][1])


def b64(c):
    return base64.b64encode(K[c][1]).decode()


def sign(c, message):
    return eddsa.new(K[c][0], 'rfc8032').sign(message)


# the keys of the channel, as published (key 1 in use, key 2 on paper)
KEY1 = 'xNiCz47zKLov6jSe9VicYhfNCA/v+rPBjEAzQsnwcww='
KEY2 = 'XPICry2F28eC7zSIT5rfVPhSCjBTBUE7Zeb0jnu9qzs='


def channel_dir(name, serial, keys, roots=(), url='https://example.invalid/latest/download/hades-manifest.json',
                chan='stable'):
    d = os.path.join(T, name)
    os.makedirs(os.path.join(d, 'keys'))
    with open(os.path.join(d, 'channel.conf'), 'w') as f:
        f.write(f'URL={url}\nCHANNEL={chan}\n')
    with open(os.path.join(d, 'release-serial'), 'w') as f:
        f.write(f'{serial}\n')
    for i, k in enumerate(keys):
        with open(os.path.join(d, 'keys', f'k{i}.pub'), 'w') as f:
            f.write(f'ed25519 {k}\n')
    if roots:
        os.makedirs(os.path.join(d, 'roots'))
        for i, k in enumerate(roots):
            with open(os.path.join(d, 'roots', f'r{i}.pub'), 'w') as f:
                f.write(f'# a root key\ned25519 {k}\n')
    return d


def policy(serial, roots, keys, floor=0, revoked=(), signers=None, extra=None, raw_roots=None, raw_keys=None):
    p = {'format': 'hades-update-policy-1', 'serial': serial, 'issued': '2026-12-20T00:00:00Z',
         'root_keys': raw_roots or [b64(c) for c in roots], 'release_keys': raw_keys or [b64(c) for c in keys],
         'floor': floor, 'revoked': list(revoked)}
    if extra:
        p.update(extra)
    data = json.dumps(p).encode()
    sigs = [{'key': kid(c), 'signature': base64.b64encode(sign(c, b'hades-update-policy-1\n' + data)).decode()}
            for c in (signers if signers is not None else roots)]
    return data, json.dumps({'format': 'hades-update-policy-signature-1', 'signatures': sigs}).encode()


def one_sig(c, prefix, data, fmt):
    return json.dumps({'format': fmt, 'key': kid(c),
                       'signature': base64.b64encode(sign(c, prefix + data)).decode()}).encode()


def manifest(serial, rserial, min_serial=1000099, name='LibreELEC-Hades-2.1-Generic.x86_64.tar', sha='0' * 64, size=10,
             signer='a', version='2.1', expires='2027-12-20T00:00:00Z'):
    m = {'format': 'hades-update-manifest-1', 'channel': 'stable', 'serial': serial, 'issued': '2026-12-20T00:00:00Z',
         'expires': expires, 'release': {'version': version, 'serial': rserial, 'min_serial': min_serial,
                                         'arch': 'Generic.x86_64', 'file': {'name': name,
                                                                            'url': f'https://example.invalid/{name}',
                                                                            'size': size, 'sha256': sha}}}
    data = json.dumps(m).encode()
    return data, one_sig(signer, b'hades-update-manifest-1\n', data, 'hades-update-signature-1')


def entry(version, serial, min_serial=1000099, arch='Generic.x86_64', sha='0' * 64, size=10):
    tar = f'LibreELEC-Hades-{version}-{arch}.tar'
    img = f'LibreELEC-Hades-{version}-{arch}.img.gz'
    return {'version': version, 'serial': serial, 'min_serial': min_serial, 'arch': arch,
            'notes': f'https://example.invalid/v{version}',
            'file': {'name': tar, 'url': f'https://example.invalid/{tar}', 'size': size, 'sha256': sha},
            'image': {'name': img, 'url': f'https://example.invalid/{img}', 'size': size + 1, 'sha256': '1' * 64}}


def releases(serial, items, signer='a', extra=None):
    c = {'format': 'hades-update-releases-1', 'channel': 'stable', 'serial': serial, 'issued': '2026-12-20T00:00:00Z',
         'releases': items}
    if extra:
        c.update(extra)
    data = json.dumps(c).encode()
    return data, one_sig(signer, b'hades-update-releases-1\n', data, 'hades-update-releases-signature-1')


def fresh(name):
    d = os.path.join(T, name)
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d)
    return d


OSR = os.path.join(T, 'os-release')
with open(OSR, 'w') as f:
    f.write('NAME="LibreELEC"\nDISTRO_ARCH="Generic.x86_64"\nBUILDER_VERSION="2.0"\n')

# ---- the channel of an image: its root keys (roots/), never one that is a release key too
C20 = channel_dir('c20', 2000099, [b64('a'), b64('b')], [b64('c')])
ch = hu.read_channel(C20)
if ch is not None and not hasattr(ch, 'roots'):
    check('channel: root keys of the image read from roots/', False, 'missing roots field')
    print(f'FAILED: {len(FAILS)} checks')
    sys.exit(1)
check('channel: root keys of the image read from roots/', ch is not None and set(ch.roots) == {kid('c')}
      and set(ch.keys) == {kid('a'), kid('b')}, ch and ch.roots)
CX = channel_dir('cx', 2000099, [b64('a')], [b64('a'), b64('c')])
check('channel: a root key that is a release key too is no root key', set(hu.read_channel(CX).roots) == {kid('c')})
CN = channel_dir('cn', 2000099, [b64('a')])
check('channel: an image without roots/ has no root keys (no policy taken)', hu.read_channel(CN).roots == {})

# ---- the policy: taken from a root key of the image, and from its own
TD = fresh('trust1')
d, s = policy(1, 'c', 'b', floor=1030299)
p = hu.accept_policy(d, s, ch)
check('policy: signed by the root key of the image, taken', p.serial == 1 and set(p.keys) == {kid('b')} and p.floor == 1030299)
raises('policy: signed by a root key that the image does not have', hu.Untrusted,
       hu.accept_policy, *policy(1, 'd', 'b'), ch, contains='not signed by a root key that this system trusts')
raises('policy: signed by a release key of the image (no root key)', hu.Untrusted,
       hu.accept_policy, *policy(1, 'c', 'b', signers='a'), ch, contains='not signed by a root key')
raises('policy: a new root key not signed by itself', hu.Untrusted,
       hu.accept_policy, *policy(1, 'd', 'b', signers='c'), ch, contains='its own root keys')
raises('policy: a field more', hu.Untrusted, hu.accept_policy, *policy(1, 'c', 'b', extra={'expires': 'x'}), ch)
d2, s2 = policy(1, 'c', 'b')
d2 = d2.replace(b'"floor": 0, ', b'')
raises('policy: a field missing (its signature made over it)', hu.Untrusted, hu.accept_policy, d2,
       json.dumps({'format': 'hades-update-policy-signature-1', 'signatures': [
           {'key': kid('c'), 'signature': base64.b64encode(sign('c', b'hades-update-policy-1\n' + d2)).decode()}]}).encode(),
       ch)
raises('policy: a key that is a root key and a release key', hu.Untrusted,
       hu.accept_policy, *policy(1, 'c', 'cb'), ch, contains='root key and a release key')
raises('policy: five root keys', hu.Untrusted, hu.accept_policy,
       *policy(1, 'c', 'b', raw_roots=[b64(x) for x in 'cdea'] + [b64('b')], signers='c'), ch)
raises('policy: a release key twice', hu.Untrusted, hu.accept_policy, *policy(1, 'c', 'bb'), ch, contains='twice')
raises('policy: a revoked serial twice', hu.Untrusted, hu.accept_policy, *policy(1, 'c', 'b', revoked=[5, 5]), ch)
raises('policy: a signature of the policy over other bytes', hu.Untrusted, hu.accept_policy,
       policy(1, 'c', 'b')[0], policy(2, 'c', 'b')[1], ch)
raises('policy: the signature format of a manifest', hu.Untrusted, hu.accept_policy, d,
       one_sig('c', b'hades-update-policy-1\n', d, 'hades-update-signature-1'), ch)
raises('policy: an image without root keys takes none', hu.Untrusted, hu.accept_policy, d, s, hu.read_channel(CN))

# kept, read back, and checked again
hu.keep_policy(p, TD)
check('policy: kept in a folder for its owner only', (os.stat(TD).st_mode & 0o777) == 0o700
      and (os.stat(os.path.join(TD, 'policy.json')).st_mode & 0o777) == 0o600)
t = hu.trust(ch, TD)
check('trust: the release keys of the policy in place of the image\'s', set(t.keys) == {kid('b')} and t.floor == 1030299
      and t.policy is not None)
check('trust: without root keys in the image, the policy kept is not used', hu.trust(hu.read_channel(CN), TD).policy is None)
# damaged: the policy kept with other bytes
k = json.load(open(os.path.join(TD, 'policy.json')))
check('policy: kept as a chain of one policy', k.get('format') == 'hades-update-kept-2' and len(k.get('chain', [])) == 1, k)
bad = dict(k, chain=[dict(k['chain'][0], data=base64.b64encode(policy(1, 'c', 'a')[0]).decode())])
TDB = fresh('trust-bad')
with open(os.path.join(TDB, 'policy.json'), 'w') as f:
    json.dump(bad, f)
tb = hu.trust(ch, TDB)
check('trust: a policy kept that its signature does not match is not taken (and said)', tb.policy is None
      and set(tb.keys) == {kid('a'), kid('b')} and tb.note and 'not one' in tb.note, tb.note)

# newer, older, the same; never lower
stored = hu.stored_policy(TD, ch.roots)
raises('policy: older than the one taken', hu.Untrusted, hu.accept_policy, *policy(1, 'c', 'a', floor=1030299), ch,
       stored=hu.parse_policy(*policy(2, 'c', 'b', floor=1030299)), contains='older')
check('policy: the same one again changes nothing', hu.accept_policy(d, s, ch, stored) is stored)
raises('policy: another one with the same serial', hu.Untrusted, hu.accept_policy, *policy(1, 'c', 'a', floor=1030299), ch,
       stored=stored, contains='serial')
raises('policy: a lower floor', hu.Untrusted, hu.accept_policy, *policy(2, 'c', 'b', floor=1030199), ch, stored=stored,
       contains='lowers the floor')
s3 = hu.accept_policy(*policy(3, 'c', 'b', floor=1030299, revoked=[2000099]), ch, stored=stored)
raises('policy: a revocation taken back', hu.Untrusted, hu.accept_policy, *policy(4, 'c', 'b', floor=1030299), ch,
       stored=s3, contains='takes back')
check('policy: a higher floor and more revoked are taken',
      hu.accept_policy(*policy(4, 'c', 'b', floor=2000099, revoked=[2000099, 2000199]), ch, stored=s3).floor == 2000099)

# rotation of the root: the old one and the new one sign; then the new one alone
rot = hu.accept_policy(*policy(5, 'd', 'b', floor=1030299, signers='cd'), ch, stored=stored)
check('rotation: a new root key signed by the old one and by itself is taken', set(rot.roots) == {kid('d')})
raises('rotation: then the old root key alone is no longer trusted', hu.Untrusted, hu.accept_policy,
       *policy(6, 'c', 'b', floor=1030299), ch, stored=rot, contains='not signed by a root key that this system trusts')
check('rotation: and the new one alone is', hu.accept_policy(*policy(6, 'd', 'a', floor=1030299), ch, stored=rot).serial == 6)
raises('rotation: a new root key signed only by the old one is not taken', hu.Untrusted, hu.accept_policy,
       *policy(5, 'd', 'b', floor=1030299, signers='c'), ch, stored=stored, contains='its own root keys')

# update_policy, through the channel (fetch stood in for)
SERVED = {}
real_fetch = hu.fetch


def fake_fetch(url, limit, timeout=30, context=None):
    if url not in SERVED:
        raise hu.Missing(f'{url}: HTTP 404', 'HTTP 404')
    data = SERVED[url]
    if isinstance(data, Exception):
        raise data
    if len(data) > limit:
        raise hu.Untrusted('more than it may have')
    return data


hu.fetch = fake_fetch
TD2 = fresh('trust2')
t2, note = hu.update_policy(ch, TD2)
check('update_policy: none published, the keys of the image, and said', t2.policy is None and 'no policy' in (note or ''), note)
base = 'https://example.invalid/latest/download/'
SERVED[base + 'hades-policy.json'], SERVED[base + 'hades-policy.json.sig'] = policy(1, 'c', 'b', floor=1030299)
t2, note = hu.update_policy(ch, TD2)
check('update_policy: taken and kept', t2.policy is not None and t2.policy.serial == 1 and os.path.exists(
    os.path.join(TD2, 'policy.json')), note)
t2b, note = hu.update_policy(ch, TD2)
check('update_policy: the same one again, nothing to say', t2b.policy.serial == 1 and note is None, note)
SERVED[base + 'hades-policy.json'], SERVED[base + 'hades-policy.json.sig'] = policy(2, 'c', 'b', floor=1000099)
t2c, note = hu.update_policy(ch, TD2)
check('update_policy: a lower floor is not taken, the one kept stays', t2c.policy.serial == 1 and t2c.floor == 1030299
      and 'lowers the floor' in (note or ''), note)
SERVED[base + 'hades-policy.json'] = hu.Transient('cut')
t2d, note = hu.update_policy(ch, TD2)
check('update_policy: a cut leaves the trust as it was', t2d.policy.serial == 1 and 'not taken' in (note or ''), note)
# (a policy published in part, one of the two files without the other: not "none published", and the trust as it was)
SERVED[base + 'hades-policy.json'], pol_sig = policy(3, 'c', 'b', floor=1030299)
SERVED.pop(base + 'hades-policy.json.sig')
t2e, note = hu.update_policy(ch, TD2)
check('update_policy: the policy without its signature: not taken, said so, the trust as it was',
      t2e.policy.serial == 1 and 'its signature is not' in (note or '') and 'none published' not in (note or ''), note)
SERVED.pop(base + 'hades-policy.json')
SERVED[base + 'hades-policy.json.sig'] = pol_sig
t2f, note = hu.update_policy(ch, TD2)
check('update_policy: the signature without its policy: not taken, said so, the trust as it was',
      t2f.policy.serial == 1 and 'is not there, its signature is' in (note or ''), note)
SERVED.pop(base + 'hades-policy.json.sig')
# (a newer policy, taken, that cannot be kept (a storage that is full): it rules this look all the same, what it
# withdraws is not offered, and since 3.0 it says that it is not kept, so that nothing is taken with it (ui_test.py);
# it is kept at the next look)
TD2K = fresh('trust2k')
SERVED[base + 'hades-policy.json'], SERVED[base + 'hades-policy.json.sig'] = policy(1, 'c', 'b', floor=1030299)
hu.update_policy(ch, TD2K)
SERVED[base + 'hades-policy.json'], SERVED[base + 'hades-policy.json.sig'] = policy(4, 'c', 'b', floor=1030299,
                                                                                  revoked=(2000199,))
real_keep_policy = hu.keep_policy


def storage_full(*args, **kw):
    raise OSError(28, 'No space left on device')


hu.keep_policy = storage_full
try:
    t2g, note = hu.update_policy(ch, TD2K)
finally:
    hu.keep_policy = real_keep_policy
check('update_policy: a newer one that cannot be kept rules this look all the same, said so', t2g.policy is not None
      and t2g.policy.serial == 4 and hu.withdrawn(t2g, 2000199) and 'cannot be kept' in (note or ''), note)
check('update_policy: and it says that it is not kept, and why', 'No space left' in (getattr(t2g, 'unkept', None) or ''), note)
check('update_policy: the one kept stays until then', hu.trust(ch, TD2K).policy.serial == 1)
t2h, note = hu.update_policy(ch, TD2K)
check('update_policy: kept at the next look', t2h.policy.serial == 4 and hu.trust(ch, TD2K).policy.serial == 4
      and not getattr(t2h, 'unkept', None)
      and 'taken' in (note or ''), note)
SERVED.pop(base + 'hades-policy.json')
SERVED.pop(base + 'hades-policy.json.sig')

# ---- the policy kept holds together from the root keys of the image: a program that writes the storage cannot choose
# what this system trusts; and its copy in the boot partition, for the init (anchor)


def kept_file(folder, pairs, fmt='hades-update-kept-2'):
    os.makedirs(folder, exist_ok=True)
    links = [{'data': base64.b64encode(x).decode(), 'signature': base64.b64encode(y).decode()} for x, y in pairs]
    obj = dict(links[0], format=fmt) if fmt == 'hades-update-kept-1' else {'format': fmt, 'chain': links}
    path = os.path.join(folder, 'policy.json')
    with open(path, 'w') as f:
        json.dump(obj, f)
    return path


def chain_serials(folder):
    k = json.load(open(os.path.join(folder, 'policy.json')))
    return [json.loads(base64.b64decode(x['data']))['serial'] for x in k['chain']]


self_signed = policy(9, 'd', 'e', signers='d')
TDS = fresh('trust-self')
kept_file(TDS, [self_signed])
ts = hu.trust(ch, TDS)
check('chain: a policy written into the storage, signed by a root key of its own, is not taken (and said)',
      ts.policy is None and set(ts.keys) == {kid('a'), kid('b')} and 'no policy kept is signed by a root key of this image'
      in (ts.note or ''),
      ts.note)
TDS1 = fresh('trust-self1')
kept_file(TDS1, [self_signed], 'hades-update-kept-1')
check('chain: nor in the format of before 2.0', hu.trust(ch, TDS1).policy is None)
TDS2 = fresh('trust-self2')
kept_file(TDS2, [policy(1, 'c', 'b'), self_signed])
check('chain: nor after a policy of the channel', hu.trust(ch, TDS2).policy is None)
TD1 = fresh('trust-kept1')
kept_file(TD1, [policy(1, 'c', 'b', floor=1030299)], 'hades-update-kept-1')
check('chain: a policy kept before 2.0 (one policy) is read', hu.stored_policy(TD1, ch.roots).serial == 1)
raises('chain: without the root keys of the image, no policy kept is taken', hu.ChannelError, hu.stored_policy, TD1,
       contains='trusts no root key')
TDR = fresh('trust-rot')
p1 = hu.accept_policy(*policy(1, 'c', 'b'), ch)
hu.keep_policy(p1, TDR, ch.roots)
p5 = hu.accept_policy(*policy(5, 'd', 'b', signers='cd'), ch, stored=p1)
hu.keep_policy(p5, TDR, ch.roots)
p6 = hu.accept_policy(*policy(6, 'd', 'a', signers='d'), ch, stored=p5)
hu.keep_policy(p6, TDR, ch.roots)
check('chain: a rotation of the root key kept from the newest policy that the root key of the image signs',
      chain_serials(TDR) == [5, 6] and hu.stored_policy(TDR, ch.roots).serial == 6
      and set(hu.trust(ch, TDR).keys) == {kid('a')}, chain_serials(TDR))
p7 = hu.accept_policy(*policy(7, 'e', 'b', signers='de'), ch, stored=p6)
hu.keep_policy(p7, TDR, ch.roots)
p8 = hu.accept_policy(*policy(8, 'e', 'b', signers='e'), ch, stored=p7)
hu.keep_policy(p8, TDR, ch.roots)
p9 = hu.accept_policy(*policy(9, 'e', 'b', signers='e'), ch, stored=p8)
hu.keep_policy(p9, TDR, ch.roots)
check('chain: only the policies that the next one needs are kept (it grows with the root keys, not each policy)',
      chain_serials(TDR) == [5, 7, 9] and hu.stored_policy(TDR, ch.roots).serial == 9, chain_serials(TDR))
K9 = open(os.path.join(TDR, 'policy.json'), 'rb').read()
CE = hu.read_channel(channel_dir('ce', 2000099, [b64('a'), b64('b')], [b64('e')]))
check('chain: an image that brings the new root key starts from the newest policy that it signs',
      hu.stored_policy(TDR, CE.roots).serial == 9)
kk = json.load(open(os.path.join(TDR, 'policy.json')))
TDG = fresh('trust-gap')
with open(os.path.join(TDG, 'policy.json'), 'w') as f:
    json.dump(dict(kk, chain=[kk['chain'][0], kk['chain'][2]]), f)
tg = hu.trust(ch, TDG)
check('chain: a policy taken out of the chain, not taken (and said)', tg.policy is None and tg.note, tg.note)
TDL = fresh('trust-long')
with open(os.path.join(TDL, 'policy.json'), 'w') as f:
    json.dump(dict(kk, chain=kk['chain'] * 6), f)
check('chain: more policies than a chain holds, not taken', hu.trust(ch, TDL).policy is None)

# the copy in the boot partition (anchor_in: what the init copied of it; anchor_out: the new copy for it)
AIN, AOUT, TDA = os.path.join(T, 'anchor-in.json'), os.path.join(T, 'anchor-out.json'), os.path.join(T, 'trust-anchor')


def anchor_case(kept, copy):
    for x in (AIN, AOUT):
        if os.path.exists(x):
            os.remove(x)
    shutil.rmtree(TDA, ignore_errors=True)
    os.makedirs(TDA)
    if isinstance(kept, bytes):
        with open(os.path.join(TDA, 'policy.json'), 'wb') as f:
            f.write(kept)
    elif kept is not None:
        kept_file(TDA, kept)
    if isinstance(copy, bytes):
        with open(AIN, 'wb') as f:
            f.write(copy)
    elif copy is not None:
        kept_file(T, copy)
        os.replace(os.path.join(T, 'policy.json'), AIN)
    return hu.anchor(AIN, AOUT, C20, TDA)


def kept_now():
    try:
        return open(os.path.join(TDA, 'policy.json'), 'rb').read()
    except FileNotFoundError:
        return None


said = anchor_case(K9, None)
check('anchor: no copy yet, the policy kept becomes the copy', said == 'policy 9 anchored in the boot partition'
      and open(AOUT, 'rb').read() == K9, said)
said = anchor_case([policy(1, 'c', 'b')], K9)
check('anchor: an older policy kept is not taken, the copy put back', 'policy 1 is older than policy 9' in said
      and 'put back' in said and kept_now() == K9 and not os.path.exists(AOUT), said)
said = anchor_case(None, K9)
check('anchor: no policy kept, the copy put back', 'there is none' in said and kept_now() == K9, said)
said = anchor_case([self_signed], K9)
check('anchor: a policy kept that the channel did not sign, the copy put back',
      'no policy kept is signed by a root key of this image' in said and kept_now() == K9, said)
said = anchor_case([policy(9, 'c', 'a')], K9)
check('anchor: another policy with the serial of the copy, the copy put back', 'another policy' in said
      and kept_now() == K9, said)
FLOOR = [policy(3, 'c', 'b', floor=2000099, revoked=[2000199])]
said = anchor_case([policy(4, 'c', 'b', floor=1000099, revoked=[2000199])], FLOOR)
check('anchor: a lower floor, the copy put back', 'lowers the floor' in said and kept_now() == open(AIN, 'rb').read(), said)
said = anchor_case([policy(4, 'c', 'b', floor=2000099)], FLOOR)
check('anchor: a revocation taken back, the copy put back', 'takes back' in said and kept_now() == open(AIN, 'rb').read(), said)
TDN = fresh('trust-newer')
with open(os.path.join(TDN, 'policy.json'), 'wb') as f:
    f.write(K9)
hu.keep_policy(hu.accept_policy(*policy(10, 'e', 'b', floor=1030299, signers='e'), ch, stored=p9), TDN, ch.roots)
K10 = open(os.path.join(TDN, 'policy.json'), 'rb').read()
said = anchor_case(K10, K9)
check('anchor: a newer policy that the channel signed becomes the copy', said == 'policy 10 anchored in the boot partition'
      and open(AOUT, 'rb').read() == K10 and kept_now() == K10, said)
said = anchor_case(K9, [self_signed])
check('anchor: a copy that is not one is made again from the policy kept', 'policy 9 anchored' in said
      and 'the copy there was not one' in said and open(AOUT, 'rb').read() == K9, said)
said = hu.anchor(AIN, AOUT, CN, TDA)
check('anchor: an image without root keys, nothing to anchor', said.startswith('nothing to anchor'), said)

# ---- what the policy changes in a manifest: the keys, the floor, the revocations
now = hu.parse_time('2026-12-21T00:00:00Z')
t = hu.trust(ch, TD)
m, sm = manifest(2000199000, 2000199, signer='b')
check('manifest: signed by the release key of the policy, offered', hu.decide(m, sm, ch, 'Generic.x86_64', now, True, 0,
                                                                              trust=t)[1] == hu.OFFER)
m, sm = manifest(2000199000, 2000199, signer='a')
raises('manifest: signed by a key of the image that the policy dropped', hu.Untrusted, hu.decide, m, sm, ch,
       'Generic.x86_64', now, True, 0, trust=t, contains='does not trust')
check('manifest: without a policy (trust None), the keys of the image as before',
      hu.decide(m, sm, ch, 'Generic.x86_64', now, True, 0)[1] == hu.OFFER)
tr = hu.Trust({kid('b'): K['b'][1]}, floor=2000099, revoked=frozenset({2000199}))
m, sm = manifest(2000199000, 2000199, signer='b')
check('manifest: a revoked release is withdrawn, not offered',
      hu.decide(m, sm, ch, 'Generic.x86_64', now, True, 0, trust=tr)[1] == hu.WITHDRAWN)
ch19 = hu.Channel(ch.url, ch.name, ch.keys, 1030299, ch.roots)
m, sm = manifest(2000199000, 2000099, signer='b')
check('manifest: a release below the floor is withdrawn, not offered',
      hu.decide(m, sm, ch19, 'Generic.x86_64', now, True, 0,
                trust=hu.Trust({kid('b'): K['b'][1]}, floor=2000199))[1] == hu.WITHDRAWN)

# the manifest of 1.3.2 as it was published, signed by key 1
pm = open(os.path.join(REF, 'hades-manifest.json'), 'rb').read()
ps = open(os.path.join(REF, 'hades-manifest.json.sig'), 'rb').read()
CPUB = channel_dir('cpub', 1030199, [KEY1, KEY2], [b64('c')])
cpub = hu.read_channel(CPUB)
when = hu.parse_time('2026-12-05T00:00:00Z')
check('published 1.3.2: with the keys of the image (no policy)',
      hu.decide(pm, ps, cpub, 'Generic.x86_64', when, True, 0)[1] == hu.OFFER)
tp = hu.Trust(hu.parse_policy(*policy(1, 'c', '', raw_keys=[KEY1, KEY2])).keys)
check('published 1.3.2: through a policy that keeps keys 1 and 2',
      hu.decide(pm, ps, cpub, 'Generic.x86_64', when, True, 0, trust=tp)[1] == hu.OFFER)
tq = hu.Trust(hu.parse_policy(*policy(1, 'c', '', raw_keys=[KEY2])).keys)
raises('published 1.3.2: through a policy that dropped key 1 (leaked)', hu.Untrusted, hu.decide, pm, ps, cpub,
       'Generic.x86_64', when, True, 0, trust=tq, contains='does not trust')

# ---- the list of releases
items = [entry('1.3.2', 1030299), entry('2.0', 2000099), entry('2.0.1', 2000199), entry('2.1', 2100099, min_serial=2000199),
         entry('2.0', 2000099, arch='Generic-legacy.x86_64')]
rd, rs = releases(3, items, signer='b')
c = hu.parse_releases(rd, 'stable')
check('list: read', len(c['releases']) == 5)
raises('list: a field more', hu.Untrusted, hu.parse_releases, releases(3, items, extra={'expires': 'x'})[0], 'stable')
raises('list: of another channel', hu.Untrusted, hu.parse_releases, rd, 'beta', contains='channel')
raises('list: a release twice', hu.Untrusted, hu.parse_releases, releases(3, items + [entry('2.0', 2000099)])[0], 'stable',
       contains='twice')
bad_items = [dict(entry('2.0', 2000099), image=dict(entry('2.0', 2000099)['image'], name='x.img'))]
raises('list: an image that is not an .img.gz', hu.Untrusted, hu.parse_releases, releases(3, bad_items)[0], 'stable')
bad_items = [dict(entry('2.0', 2000099), min_serial=2000199)]
raises('list: a min_serial above the serial', hu.Untrusted, hu.parse_releases, releases(3, bad_items)[0], 'stable')
raises('list: signed by a key that is not trusted', hu.Untrusted, hu.verify_releases, rd,
       one_sig('a', b'hades-update-releases-1\n', rd, 'hades-update-releases-signature-1'), t.keys)
raises('list: a signature of a manifest is not one of a list', hu.Untrusted, hu.verify_releases, rd,
       one_sig('b', b'hades-update-manifest-1\n', rd, 'hades-update-releases-signature-1'), t.keys)
TD3 = fresh('trust3')
SERVED[base + 'hades-releases.json'], SERVED[base + 'hades-releases.json.sig'] = rd, rs
got = hu.fetch_releases(ch, t, TD3)
check('list: fetched, its serial kept', got[0]['serial'] == 3 and hu.stored_serial(
    os.path.join(TD3, 'releases-serial.json'), 'stable') == 3)
# (fetched, not only read: a list that a trusted key does not sign is not taken, and nothing of it is kept)
SERVED[base + 'hades-releases.json'], SERVED[base + 'hades-releases.json.sig'] = releases(4, items, signer='a')
raises('list: fetched, signed by a key that is not trusted', hu.Untrusted, hu.fetch_releases, ch, t, TD3,
       contains='does not trust')
check('list: its serial is not kept then', hu.stored_serial(os.path.join(TD3, 'releases-serial.json'), 'stable') == 3)
SERVED[base + 'hades-releases.json'], SERVED[base + 'hades-releases.json.sig'] = rd, rs
# (a list published in part: not "none published"; none of the two: none published)
SERVED.pop(base + 'hades-releases.json.sig')
raises('list: the list without its signature, not "none published"', hu.Untrusted, hu.fetch_releases, ch, t, TD3,
       contains='its signature is not')
SERVED.pop(base + 'hades-releases.json')
SERVED[base + 'hades-releases.json.sig'] = rs
raises('list: the signature without its list, not "none published"', hu.Untrusted, hu.fetch_releases, ch, t, TD3,
       contains='is not there, its signature is')
SERVED.pop(base + 'hades-releases.json.sig')
raises('list: neither of the two, none published', hu.Missing, hu.fetch_releases, ch, t, TD3)
SERVED[base + 'hades-releases.json'], SERVED[base + 'hades-releases.json.sig'] = releases(2, items, signer='b')
raises('list: older than the one taken', hu.Untrusted, hu.fetch_releases, ch, t, TD3, contains='older')
# (its serial kept with the SHA-256 of its bytes: with that serial, that list and no other)
LS = os.path.join(TD3, 'releases-serial.json')
with open(LS, 'rb') as f:
    kept3 = json.loads(f.read())
check('list: its serial kept with the SHA-256 of its bytes', kept3.get('serial') == 3
      and kept3.get('sha256') == hashlib.sha256(rd).hexdigest(), kept3)
rs_other = json.dumps(json.loads(rs), indent=1).encode()
SERVED[base + 'hades-releases.json'], SERVED[base + 'hades-releases.json.sig'] = rd, rs_other
check('list: the same list again, with its signature file written another way: taken',
      rs_other != rs and hu.fetch_releases(ch, t, TD3)[0]['serial'] == 3)
SERVED[base + 'hades-releases.json'], SERVED[base + 'hades-releases.json.sig'] = releases(3, items[:4], signer='b')
raises('list: another list with the serial of the one taken, not taken', hu.Untrusted, hu.fetch_releases, ch, t, TD3,
       contains='not the one taken before')
with open(LS, 'w') as f:
    f.write(json.dumps({'channel': 'stable', 'serial': 3}))
SERVED[base + 'hades-releases.json'], SERVED[base + 'hades-releases.json.sig'] = rd, rs
got = hu.fetch_releases(ch, t, TD3)
with open(LS, 'rb') as f:
    kept3 = json.loads(f.read())
check('list: a serial kept without its SHA-256 (by a client of before): the list taken, and its SHA-256 kept now',
      got[0]['serial'] == 3 and kept3.get('sha256') == hashlib.sha256(rd).hexdigest(), kept3)
real_write = hu._write


def full_write(path, data):
    raise OSError(28, 'No space left on device')


hu._write = full_write
try:
    SERVED[base + 'hades-releases.json'], SERVED[base + 'hades-releases.json.sig'] = releases(4, items, signer='b')
    raises('list: a newer list whose serial cannot be kept, not used', hu.ChannelError, hu.fetch_releases, ch, t, TD3,
           contains='cannot be kept')
finally:
    hu._write = real_write
check('list: the serial kept as it was', hu.stored_serial(LS, 'stable') == 3)
got = hu.fetch_releases(ch, t, TD3)
check('list: a newer list, taken and kept', got[0]['serial'] == 4 and hu.stored_serial(LS, 'stable') == 4)
ch20 = hu.Channel(ch.url, ch.name, ch.keys, 2000099, ch.roots)
kinds = [(r['version'], k) for r, k in hu.choices(c, ch20, 'Generic.x86_64', hu.Trust(t.keys, 1030299, frozenset({2000199})))]
check('choices: newest first, this architecture, withdrawn left out',
      kinds == [('2.1', hu.REINSTALL), ('2.0', hu.CURRENT), ('1.3.2', hu.OLDER)], kinds)
kinds = [(r['version'], k) for r, k in hu.choices(c, ch20, 'Generic.x86_64', hu.Trust(t.keys, 2000099))]
check('choices: below the floor left out', kinds == [('2.1', hu.REINSTALL), ('2.0.1', hu.OFFER), ('2.0', hu.CURRENT)], kinds)

# ---- the proof kept next to a file, and what the init takes
TDK = fresh('trust-kept')
hu.keep_policy(hu.parse_policy(*policy(1, 'c', 'b', floor=1030299)), TDK)


def placed_tar(folder, version, serial, proof='list', min_serial=1000099, signer='b', items_extra=()):
    name = f'LibreELEC-Hades-{version}-Generic.x86_64.tar'
    body = f'the update {version}'.encode()
    sha = hashlib.sha256(body).hexdigest()
    with open(os.path.join(folder, name), 'wb') as f:
        f.write(body)
    e = entry(version, serial, min_serial, sha=sha, size=len(body))
    if proof == 'list':
        hu.keep_releases_proof(folder, *releases(4, [e] + list(items_extra), signer=signer))
    else:
        hu.keep_proof(folder, *manifest(5, serial, min_serial, name=name, sha=sha, size=len(body), signer=signer,
                                        version=version))
    return os.path.join(folder, name), e


U = fresh('update1')
tarp, e = placed_tar(U, '2.0.1', 2000199)
check('kept: a newer release from the list', hu.check_kept(U, tarp, C20, OSR, trust_dir=TDK) == '2.0.1')
B = []
check('kept: a newer release is not going back (nothing for the init to ask)',
      hu.check_kept(U, tarp, C20, OSR, trust_dir=TDK, back=B) == '2.0.1' and B == [], B)
U = fresh('update2')
tarp, e = placed_tar(U, '1.3.2', 1030299)
raises('kept: an older release from the list, without the yes at the screen', hu.ChannelError, hu.check_kept, U, tarp,
       C20, OSR, trust_dir=TDK, contains='needs the yes')
hu.consent_rollback(dict(e, file=dict(e['file'], sha256='f' * 64)), TDK)
raises('kept: an older release, with a yes for other bytes', hu.ChannelError, hu.check_kept, U, tarp, C20, OSR,
       trust_dir=TDK, contains='needs the yes')
hu.consent_rollback(e, TDK)
check('kept: an older release, with the yes for that file', hu.check_kept(U, tarp, C20, OSR, trust_dir=TDK) == '1.3.2')
B = []
check('kept: going back is told to the init (it asks for a press)',
      hu.check_kept(U, tarp, C20, OSR, trust_dir=TDK, back=B) == '1.3.2' and B == ['1.3.2'], B)
check('kept: the yes is in the trust folder, for its owner only',
      (os.stat(os.path.join(TDK, 'rollback.json')).st_mode & 0o777) == 0o600)
U = fresh('update3')
tarp, e = placed_tar(U, '1.3.1', 1030199)
hu.consent_rollback(e, TDK)
raises('kept: below the floor, even with the yes', hu.ChannelError, hu.check_kept, U, tarp, C20, OSR, trust_dir=TDK,
       contains='withdrawn')
hu.forget_rollback(TDK)
check('kept: the yes forgotten', not os.path.exists(os.path.join(TDK, 'rollback.json')))
U = fresh('update4')
tarp, e = placed_tar(U, '1.3.2', 1030299, proof='manifest')
hu.consent_rollback(e, TDK)
raises('kept: an older release from a manifest, never (even with a yes)', hu.ChannelError, hu.check_kept, U, tarp, C20,
       OSR, trust_dir=TDK, contains='not newer')
hu.forget_rollback(TDK)
U = fresh('update5')
tarp, e = placed_tar(U, '2.0', 2000099)
raises('kept: the release that runs, with Secure Boot (same=False)', hu.ChannelError, hu.check_kept, U, tarp, C20, OSR,
       trust_dir=TDK, contains='not newer')
check('kept: the release that runs, without Secure Boot (same=True)',
      hu.check_kept(U, tarp, C20, OSR, same=True, trust_dir=TDK) == '2.0')
U = fresh('update6')
tarp, e = placed_tar(U, '2.0.1', 2000199, proof='manifest')
check('kept: a newer release from its manifest, as before', hu.check_kept(U, tarp, C20, OSR, trust_dir=TDK) == '2.0.1')
with open(tarp, 'ab') as f:
    f.write(b'x')
raises('kept: other bytes than the signed ones', hu.ChannelError, hu.check_kept, U, tarp, C20, OSR, trust_dir=TDK,
       contains='SHA-256')
U = fresh('update6b')
tarp, e = placed_tar(U, '2.1', 2100099, min_serial=2000199)
raises('kept: a newer release that cannot be installed over this one', hu.ChannelError, hu.check_kept, U, tarp, C20, OSR,
       trust_dir=TDK, contains='it needs 2000199 or newer')
U = fresh('update7')
tarp, e = placed_tar(U, '2.0.1', 2000199, signer='a')
raises('kept: a list signed by a key that the policy dropped', hu.ChannelError, hu.check_kept, U, tarp, C20, OSR,
       trust_dir=TDK, contains='does not trust')
U = fresh('update8')
with open(os.path.join(U, 'x.tar'), 'wb') as f:
    f.write(b'x')
raises('kept: no proof at all', hu.ChannelError, hu.check_kept, U, os.path.join(U, 'x.tar'), C20, OSR, trust_dir=TDK,
       contains='no signed manifest next to the update')
U = fresh('update9')
tarp, e = placed_tar(U, '2.0.1', 2000199, proof='manifest')
hu.keep_releases_proof(U, *releases(4, [e], signer='b'))
check('kept: a list kept removes the manifest kept (one proof)', not os.path.exists(os.path.join(U, 'hades-manifest.json'))
      and os.path.exists(os.path.join(U, 'hades-releases.json')))
hu.keep_proof(U, *manifest(5, 2000199, name=e['file']['name'], sha=e['file']['sha256'], size=e['file']['size'], signer='b'))
check('kept: a manifest kept removes the list kept', not os.path.exists(os.path.join(U, 'hades-releases.json')))
U = fresh('update10')
tarp, e = placed_tar(U, '2.0.1', 2000199)
check('check-update: a newer release from the list is signed',
      hu.check_update(U, [tarp], os.path.join(U, 'none.json'), C20, OSR, trust_dir=TDK) == (hu.SIGNED, '2.0.1'))

# ---- the system of an update (check_incoming)
def new_root(name, serial, keys=('b',), roots=('c',), client=True, channel=True, **conf):
    r = fresh(name)
    if channel:
        d = channel_dir(name + '-ch', serial, [b64(x) for x in keys], [b64(x) for x in roots], **conf)
        os.makedirs(os.path.join(r, 'usr/share/hades'))
        shutil.copytree(d, os.path.join(r, 'usr/share/hades/update'))
    if client:
        os.makedirs(os.path.join(r, os.path.dirname(hu.CLIENT_FILES[0])))
        open(os.path.join(r, hu.CLIENT_FILES[0]), 'w').close()
    return r


U = fresh('inc')
tarp, e = placed_tar(U, '2.0.1', 2000199)
name = os.path.basename(tarp)
inc = hu.check_incoming(new_root('n1', 2000199), U, name, C20, TDK, OSR)
check('incoming: a signed release that keeps the channel', inc == (False, True, []), inc)
inc = hu.check_incoming(new_root('n2', 2000199, channel=False), U, name, C20, TDK, OSR)
check('incoming: signed, without a channel: refused', inc[0] and inc[1] and 'no update channel' in inc[2][0], inc)
inc = hu.check_incoming(new_root('n3', 2000299), U, name, C20, TDK, OSR)
check('incoming: signed, another release serial than the signed one: refused', inc[0] and 'signed proof says' in inc[2][0], inc)
inc = hu.check_incoming(new_root('n4', 2000199, roots=('d',)), U, name, C20, TDK, OSR)
check('incoming: signed, without the root key trusted: refused', inc[0] and 'root key' in inc[2][0], inc)
inc = hu.check_incoming(new_root('n5', 2000199, client=False), U, name, C20, TDK, OSR)
check('incoming: signed, without the client: refused', inc[0] and 'no client' in inc[2][0], inc)
inc = hu.check_incoming(new_root('n5c', 2000199, chan='beta'), U, name, C20, TDK, OSR)
check('incoming: signed, another channel: refused', inc[0] and inc[1] and len(inc[2]) == 1
      and 'another update channel ("beta"' in inc[2][0], inc)
inc = hu.check_incoming(new_root('n5u', 2000199, url='https://example.invalid/other/hades-manifest.json'), U, name, C20,
                        TDK, OSR)
check('incoming: signed, the channel at another address: refused', inc[0] and inc[1] and len(inc[2]) == 1
      and 'another update channel' in inc[2][0] and 'example.invalid/other/' in inc[2][0], inc)
inc = hu.check_incoming(new_root('n5a', 2000199, chan='beta'), U, 'by-hand.img.gz', C20, TDK, OSR)
check('incoming: approved (not signed), another channel: installed, said', not inc[0] and not inc[1]
      and any('another update channel' in p for p in inc[2]), inc)
inc = hu.check_incoming(new_root('n6', 2000199, channel=False), U, 'by-hand.img.gz', C20, TDK, OSR)
check('incoming: approved (not signed), without a channel: installed, said', not inc[0] and not inc[1] and inc[2], inc)
inc = hu.check_incoming(new_root('n7', 1030199), U, 'by-hand.tar', C20, TDK, OSR)
check('incoming: approved, a release below the floor: refused', inc[0] and 'withdrawn' in inc[2][0], inc)
U2 = fresh('inc2')
tarp2, e2 = placed_tar(U2, '1.3.2', 1030299)
inc = hu.check_incoming(new_root('n8', 1030299, roots=()), U2, os.path.basename(tarp2), C20, TDK, OSR)
check('incoming: going back to a release without root keys is no problem', inc == (False, True, []), inc)
CNB = channel_dir('cnb', 2000099, [b64('a'), b64('b')])
inc = hu.check_incoming(new_root('n9', 2000199, roots=('d',)), U, name, CNB, TDK, OSR)
check('incoming: an image without root keys asks none', inc == (False, True, []), inc)

# ---- the copy of the settings
S = '/storage'
made = []
for p, body in (('.kodi/userdata/guisettings.xml', b'<settings/>'), ('.kodi/userdata/Database/MyVideos131.db', b'v' * 4000),
                ('.kodi/userdata/Database/Textures13.db', b't'), ('.kodi/userdata/Thumbnails/0/x.jpg', b'j'),
                ('.kodi/addons/packages/p.zip', b'z'), ('.kodi/temp/t', b't'),
                ('.kodi/userdata/addon_data/plugin.video.x/settings.xml', b'<s/>'), ('.config/autostart.sh', b'#'),
                ('.cache/connman/wifi/settings', b'w'), ('.cache/hades-update/approved-update.json', b'{}'),
                ('.ssh/known_hosts', b'k')):
    os.makedirs(os.path.dirname(os.path.join(S, p)), exist_ok=True)
    with open(os.path.join(S, p), 'wb') as f:
        f.write(body)
    made.append(p)
os.makedirs(os.path.join(S, '.kodi/media/empty'), exist_ok=True)
if not os.path.lexists(os.path.join(S, '.kodi/userdata/link')):
    os.symlink('/storage/videos', os.path.join(S, '.kodi/userdata/link'))
BF, SD = fresh('backups'), fresh('state')
with open(os.path.join(BF, 'mine.tar.zst'), 'wb') as f:
    f.write(b'a copy of the person')
for stamp in ('20261201T000000Z', '20261202T000000Z', '20261203T000000Z'):
    with open(os.path.join(BF, f'LibreELEC-Hades-1.3.2-{stamp}-before-update.tar.zst'), 'wb') as f:
        f.write(b'old')
what, path = hu.backup(0, BF, '2.0', state_dir=SD, now=hu.parse_time('2026-12-21T10:00:00Z'), os_release=OSR)
check('backup: made, named after the version and the time', what == hu.MADE and os.path.basename(path) ==
      'LibreELEC-Hades-2.0-20261221T100000Z-before-update.tar.zst', (what, path))
names = []
if what == hu.MADE:
    with tarfile.open(path, 'r:zst') as tz:
        members = {m.name: m for m in tz.getmembers()}
    names = sorted(members)
check('backup: the settings, as LibreELEC\'s backup names them', 'storage/.kodi/userdata/guisettings.xml' in names
      and 'storage/.kodi/userdata/Database/MyVideos131.db' in names and 'storage/.cache/connman/wifi/settings' in names
      and 'storage/.ssh/known_hosts' in names and 'storage/.config/autostart.sh' in names, names)
check('backup: without the thumbnails, the packages, the temp of Kodi and the state of the updates',
      not any(('Thumbnails' in n or 'Textures13' in n or 'addons/packages' in n or '.kodi/temp' in n or 'hades-update' in n)
              for n in names), names)
check('backup: an empty folder and a link (not what it points to)', 'storage/.kodi/media/empty' in names
      and names and members.get('storage/.kodi/userdata/link') is not None and members['storage/.kodi/userdata/link'].issym())
left = sorted(os.listdir(BF))
check('backup: the two newest of its kind kept, the person\'s untouched', left == [
    'LibreELEC-Hades-1.3.2-20261203T000000Z-before-update.tar.zst', 'LibreELEC-Hades-2.0-20261221T100000Z-before-update.tar.zst',
    'mine.tar.zst'], left)
check('backup: in a folder for its owner only', (os.stat(BF).st_mode & 0o777) == 0o700
      and (os.stat(path).st_mode & 0o777) == 0o600)
check('backup: what it came to, for the add-on (once)', hu.last_backup(os.path.join(SD, 'last-backup')) ==
      ('made', 'LibreELEC-Hades-2.0-20261221T100000Z-before-update.tar.zst')
      and hu.last_backup(os.path.join(SD, 'last-backup')) is None)
# (the room of the disk as it was: others may write to it, or free it, while this runs)
real_statvfs, st = os.statvfs, os.statvfs(BF)
os.statvfs = lambda path: st
try:
    what, missing = hu.backup(st.f_bavail * st.f_frsize, BF, '2.0', state_dir=SD, now=hu.parse_time('2026-12-22T10:00:00Z'))
finally:
    os.statvfs = real_statvfs
check('backup: not made without room for it and for what the update needs next', what == hu.SKIPPED and missing > 0
      and len([n for n in os.listdir(BF) if n.endswith('before-update.tar.zst')]) == 2, (what, missing))
check('backup: skipped, said', (hu.last_backup(os.path.join(SD, 'last-backup')) or ('',))[0] == 'skipped')
check('backup: the copy kept when 1.3.2 was left', hu.backup_for('1.3.2', BF) ==
      os.path.join(BF, 'LibreELEC-Hades-1.3.2-20261203T000000Z-before-update.tar.zst'))
check('backup: none for a version never left', hu.backup_for('1.3.1', BF) is None)
check('backup: a version with a space, as a name holds it', hu._name_version('1.0 RC2') == '1.0-RC2')
# (a copy that would leave out part of the settings is not made, and the copies before it are kept; it says which
# folder, not which files)
real_listdir, real_lstat = os.listdir, os.lstat


def cannot_list(p='.'):
    if p == os.path.join(S, '.kodi/userdata/addon_data'):
        raise OSError(5, 'Input/output error')
    return real_listdir(p)


def cannot_stat(p, *args, **kw):
    if p == os.path.join(S, '.config/autostart.sh'):
        raise OSError(5, 'Input/output error')
    return real_lstat(p, *args, **kw)


before = sorted(real_listdir(BF))
for fake, top, stamp in ((cannot_list, '/storage/.kodi', '2026-12-23T10:00:00Z'),
                         (cannot_stat, '/storage/.config', '2026-12-24T10:00:00Z')):
    if fake is cannot_list:
        os.listdir = fake
    else:
        os.lstat = fake
    try:
        got = hu.backup(0, BF, '2.0', state_dir=SD, now=hu.parse_time(stamp), os_release=OSR)
    finally:
        os.listdir, os.lstat = real_listdir, real_lstat
    check(f'backup: one that would leave out part of {top} is not made, and says so (not its files)',
          got[0] == hu.FAILED and f'part of {top},' in got[1] and 'addon_data' not in got[1]
          and 'autostart' not in got[1], got)
    check(f'backup: ... and the copies before it are kept ({top})', sorted(real_listdir(BF)) == before,
          sorted(real_listdir(BF)))
check('backup: failed, said', (hu.last_backup(os.path.join(SD, 'last-backup')) or ('',))[0] == 'failed')
# (nor written through a link in the place of its folder, or of the folder that holds it)
BT = fresh('backups-elsewhere')
os.chmod(BT, 0o755)
BL = os.path.join(fresh('backups-link'), 'backups')
os.symlink(BT, BL)
got = hu.backup(0, BL, '2.0', state_dir=SD, now=hu.parse_time('2026-12-25T10:00:00Z'), os_release=OSR)
check('backup: not through a link in the place of its folder, nor that folder\'s mode changed', got[0] == hu.FAILED
      and 'not a folder of its own' in got[1] and real_listdir(BT) == [] and (os.stat(BT).st_mode & 0o777) == 0o755,
      (got, real_listdir(BT)))
PL = os.path.join(T, 'copies-parent-link')
os.symlink(BT, PL)
got = hu.backup(0, os.path.join(PL, 'backups'), '2.0', state_dir=SD, now=hu.parse_time('2026-12-25T10:00:00Z'),
                os_release=OSR)
check('backup: nor through a link in the place of the folder that holds it', got[0] == hu.FAILED
      and 'not a folder of its own' in got[1] and real_listdir(BT) == [], (got, real_listdir(BT)))
# restore: what LibreELEC's restore does with it (backup-restore: extractall into /, filter fully_trusted) gives back the
# same files
R = fresh('restore')
with tarfile.open(path, 'r:zst') as tz:
    tz.extractall(R, filter='fully_trusted')
check('backup: restored as LibreELEC restores, the same bytes',
      open(os.path.join(R, 'storage/.kodi/userdata/Database/MyVideos131.db'), 'rb').read() == b'v' * 4000)

# ---- the manifest serial, kept where no restore takes it back
SJ, TDS = os.path.join(fresh('st'), 'state.json'), fresh('trust-serial')
hu.keep_serial(SJ, 'stable', 7, TDS)
os.remove(SJ)
check('serial: a restore that takes state.json back does not lower it', hu.taken_serial(SJ, 'stable', TDS) == 7)
hu.remember(SJ, 'stable', 9)
check('serial: the higher of the two', hu.taken_serial(SJ, 'stable', TDS) == 9)


# (keep_manifest: with its serial, the SHA-256 of the manifest taken; another manifest with that serial is refused)
def keep_m(state, serial, data, td):
    try:
        hu.keep_manifest(state, 'stable', serial, data, td)
        return 'taken'
    except hu.Untrusted as e:
        return f'refused: {e}'
    except Exception as e:
        return f'{type(e).__name__}: {e}'


SJM, TDM = os.path.join(fresh('st-m'), 'state.json'), fresh('trust-m')
got = [keep_m(SJM, 7, b'{"release": 1}', TDM), keep_m(SJM, 7, b'{"release": 1}', TDM)]
check('serial: a manifest taken, and the same bytes again', got == ['taken', 'taken']
      and hu.taken_serial(SJM, 'stable', TDM) == 7, got)
got = keep_m(SJM, 7, b'{"release": 2}', TDM)
check('serial: another manifest with the serial taken is refused', got.startswith('refused: ')
      and 'its bytes differ' in got, got)
got = keep_m(SJM, 8, b'{"release": 2}', TDM)
check('serial: a newer serial is taken', got == 'taken' and hu.taken_serial(SJM, 'stable', TDM) == 8, got)
if os.path.exists(SJM):
    os.remove(SJM)
got = keep_m(SJM, 8, b'{"release": 3}', TDM)
check('serial: refused also when a restore took state.json back', got.startswith('refused: '), got)
# (a serial kept by a client of before, without its SHA-256: it gets that of the next manifest taken)
SJO, TDO = os.path.join(fresh('st-o'), 'state.json'), fresh('trust-o')
hu.keep_serial(SJO, 'stable', 9, TDO)
got = [keep_m(SJO, 9, b'{"release": 4}', TDO), keep_m(SJO, 9, b'{"release": 5}', TDO)]
check('serial: one kept without its SHA-256 gets it from the next manifest', got[0] == 'taken'
      and got[1].startswith('refused: '), got)

# ---- the hold: automatic updates do not install the release left (or an older one) again by themselves
TH = fresh('hold')
check('hold: none, nothing held', not hu.held(2000199, TH))
hu.hold(2000199, TH)
check('hold: the release left and older ones held, a newer one not', hu.held(2000199, TH) and hu.held(2000099, TH)
      and not hu.held(2000299, TH))
hu.hold(2000099, TH)
check('hold: going back again keeps the hold of the newer release', hu.held(2000199, TH))
hu.forget_hold(TH)
check('hold: forgotten, nothing held', not hu.held(2000099, TH))
with open(os.path.join(fresh('hold-target'), 'h'), 'w') as f:
    f.write(json.dumps({'format': 'hades-update-hold-1', 'serial': 9000099}))
os.symlink(os.path.join(T, 'hold-target', 'h'), os.path.join(TH, 'hold.json'))
check('hold: a link is not read', not hu.held(2000099, TH))
os.remove(os.path.join(TH, 'hold.json'))
with open(os.path.join(TH, 'hold.json'), 'w') as f:
    f.write(json.dumps({'format': 'hades-update-hold-1', 'serial': 2000199, 'more': 1}))
check('hold: a field more, not a hold', not hu.held(2000099, TH))

# ---- the folder of the trust, a folder of its own (LibreELEC-settings-9730): a link in its place is neither read nor
# written through (the init moves it aside at the next start, and puts the policy back from the boot partition)
TDF = fresh('trust-real')
PF = hu.parse_policy(*policy(1, 'c', 'b', floor=1030299))
hu.keep_policy(PF, TDF)
hu.keep_serial(os.path.join(T, 'none.json'), 'stable', 7, TDF)
listing = sorted(os.listdir(TDF))
TDL = os.path.join(T, 'trust-link')
os.symlink(TDF, TDL)
check('trust folder: a folder of its own is read', hu.stored_policy(TDF, ch.roots) is not None
      and hu.taken_serial(os.path.join(T, 'none.json'), 'stable', TDF) == 7)
raises('trust folder: a link in its place, the policy behind it not read', OSError, hu.stored_policy, TDL, ch.roots)
raises('trust folder: a link in its place, no trust taken from it', OSError, hu.trust, ch, TDL)
raises('trust folder: a link in its place, the serial behind it not read', OSError, hu.taken_serial,
       os.path.join(T, 'none.json'), 'stable', TDL)
raises('trust folder: a link in its place, nothing kept through it', OSError, hu.keep_policy, PF, TDL)
raises('trust folder: a link in its place, no hold written through it', OSError, hu.hold, 2000199, TDL)
check('trust folder: what the link points at as it was', sorted(os.listdir(TDF)) == listing, sorted(os.listdir(TDF)))
TDN = os.path.join(T, 'trust-file')
with open(TDN, 'w') as f:
    f.write('not a folder')
raises('trust folder: a file in its place is not read', OSError, hu.stored_policy, TDN, ch.roots)
check('trust folder: one that is not there holds nothing', hu.stored_policy(os.path.join(T, 'trust-none'), ch.roots) is None)

# ---- the command line of the init
old_argv_out = io.StringIO()
U = fresh('cli')
tarp, e = placed_tar(U, '2.0.1', 2000199)
real_cd, real_td = hu.CHANNEL_DIR, hu.TRUST_DIR
hu.CHANNEL_DIR, hu.TRUST_DIR = C20, TDK
real_stdout = sys.stdout
try:
    sys.stdout = old_argv_out
    rc1 = hu.main(['hu', 'check-incoming', new_root('n10', 2000199, client=False), U, os.path.basename(tarp)])
    rc2 = hu.main(['hu', 'check-incoming', new_root('n11', 2000199), U, os.path.basename(tarp)])
    rc3 = hu.main(['hu', 'check-incoming', new_root('n12', 2000199, channel=False), U, 'by-hand.img.gz'])
finally:
    sys.stdout = real_stdout
    hu.CHANNEL_DIR, hu.TRUST_DIR = real_cd, real_td
out = old_argv_out.getvalue()
check('command line: check-incoming refuses a signed update without the client (exit 1)', rc1 == 1, out)
check('command line: check-incoming takes one that keeps the channel (exit 0)', rc2 == 0, out)
check('command line: an approved one without a channel is installed, with a warning (exit 0)', rc3 == 0
      and 'hades_update: warning: ' in out and 'installed anyway' in out, out)

# going back said at the end of the last line of check-kept and check-update (the init asks for a press then); anchor
real_ck = hu.check_kept
hu.check_kept = lambda folder, tar, *a, back=None, **kw: real_ck(folder, tar, C20, OSR, trust_dir=TDK, back=back)
UB, UN = fresh('cli-back'), fresh('cli-newer')
tarb, eb = placed_tar(UB, '1.3.2', 1030299)
tarn, _ = placed_tar(UN, '2.0.1', 2000199)
NOT_A_FOLDER = os.path.join(T, 'os-release', 'x.json')
outs = []
for args in (['check-kept', UB, tarb], ['check-update', UB, os.path.join(UB, 'none.json'), tarb], ['check-kept', UN, tarn],
             ['check-update', UN, os.path.join(UN, 'none.json'), tarn], ['anchor', AIN, AOUT], ['anchor', AIN, NOT_A_FOLDER]):
    buf = io.StringIO()
    hu.consent_rollback(eb, TDK)
    hu.CHANNEL_DIR, hu.TRUST_DIR = C20, TDK
    try:
        sys.stdout = buf
        rc = hu.main(['hu'] + args)
    finally:
        sys.stdout = real_stdout
        hu.CHANNEL_DIR, hu.TRUST_DIR = real_cd, real_td
    outs.append((rc, buf.getvalue().strip().splitlines()[-1] if buf.getvalue().strip() else ''))
hu.check_kept = real_ck
hu.forget_rollback(TDK)
GB = '; going back to an older release, with the yes of the person at the screen'
check('command line: check-kept says going back at the end of its last line', outs[0][0] == 0 and outs[0][1].endswith(GB), outs[0])
check('command line: check-update too', outs[1][0] == 0 and outs[1][1].endswith(GB), outs[1])
check('command line: a newer release, not', outs[2][0] == 0 and outs[3][0] == 0 and 'going back' not in outs[2][1] + outs[3][1],
      outs[2:4])
check('command line: anchor (exit 0, what it did on its last line)', outs[4][0] == 0
      and outs[4][1].startswith('hades_update: policy ') and 'anchored' in outs[4][1], outs[4])
check('command line: anchor that cannot write the new copy (exit 1)', outs[5][0] == 1
      and 'could not be anchored' in outs[5][1], outs[5])

# ---- (3.1) the version before, that comes back by itself (without its patch, negative.py expects none of these)
if hasattr(hu, 'check_back'):
    def put_file(path, data):
        with open(path, 'wb') as f:
            f.write(data)

    CB, TB = channel_dir('back20', 2000199, [b64('a')], [b64('c')]), fresh('trust-back')
    check('back: no policy yet: the one before may come back', hu.check_back(2000099, CB, TB) == '')
    PB = hu.accept_policy(*policy(3, 'c', 'b', floor=1030299, revoked=[2000099]), hu.read_channel(CB))
    hu.keep_policy(PB, TB)
    check('back: a withdrawn one does not come back by itself', hu.check_back(2000099, CB, TB) == 'release 2000099 has been withdrawn')
    check('back: nor one below the floor', 'withdrawn' in hu.check_back(1030199, CB, TB))
    check('back: another one does', hu.check_back(1030299, CB, TB) == '')
    check('back: a build that no channel signed: its owner decides', hu.check_back(0, CB, TB) == '')
    check('back: a system without a channel has nothing against it', hu.check_back(2000099, os.path.join(T, 'none'), TB) == '')
    put_file(os.path.join(TB, 'policy.json'), b'{')
    check('back: a policy that is not whole says so', hu.check_back(1030299, CB, TB) != '', hu.check_back(1030299, CB, TB))
    hu.CHANNEL_DIR, hu.TRUST_DIR = CB, fresh('trust-back2')
    hu.keep_policy(PB, hu.TRUST_DIR)
    got = []
    for args in (['check-back', '2000099'], ['check-back', '1030299'], ['check-back', '0'], ['check-back', 'x'], ['check-back']):
        buf, err, real_stderr = io.StringIO(), io.StringIO(), sys.stderr
        try:
            sys.stdout, sys.stderr = buf, err
            got.append(hu.main(['hu'] + args))
        except SystemExit as e:
            got.append(e.code)
        finally:
            sys.stdout, sys.stderr = real_stdout, real_stderr
    hu.CHANNEL_DIR, hu.TRUST_DIR = real_cd, real_td
    check('back: the command line: 1 for a withdrawn one, 0 for the others, and no other word is taken for a serial',
          got[:3] == [1, 0, 0] and all(g not in (0, 1) for g in got[3:]), got)
    KEEP = fresh('kept')
    KR, KC = os.path.join(KEEP, 'record'), os.path.join(KEEP, 'SYSTEM')
    put_file(KC, b'x')
    tk = hu.Trust({}, 1030299, {2000099})
    got = []
    for text in (b'KERNEL a\nVERSION 2.0.1\nSERIAL 2000199\n', b'VERSION 2.0.1\nSERIAL 0\n', b'VERSION 2.0\nSERIAL 2000099\n', b'SERIAL 2000199\n',
                 b'VERSION 2.0.1\n', b'VERSION $(x)\nSERIAL 2000199\n', b'\xff\xfe', b'VERSION 2.0.1\nSERIAL 2000199\n' + b'x' * 70000):
        put_file(KR, text)
        got.append(hu.kept_version((KR, KC), tk))
    check('back: kept version: its two words, and nothing where one is missing, strange or withdrawn', got == [
        ('2.0.1', 2000199), ('2.0.1', 0), None, None, None, None, None, None], got)
    put_file(KR, b'VERSION 2.0.1\nSERIAL 2000199\n')
    os.unlink(KC)
    check('back: kept version: none without its copy, nor where there is no place for one',
          (hu.kept_version((KR, KC), tk), hu.kept_version(None, tk)) == (None, None))
    os.symlink('/etc/passwd', KC)
    check('back: kept version: nor through a link', hu.kept_version((KR, KC), tk) is None)
    RS = os.path.join(fresh('result-back'), 'r')
    got = []
    for text in (b'hades-update-result-1 went-back-failed 2000199\n2.0.1, 2.0\n', b'hades-update-result-1 went-back-asked 0\nx, 2.0\n',
                 b'hades-update-result-1 went-back 0\n'):
        put_file(RS, text)
        got.append(hu.last_result(RS))
    check('back: result: the words of the init for a version that went back', got == [
        ('went-back-failed', 2000199, '2.0.1, 2.0'), ('went-back-asked', 0, 'x, 2.0'), None], got)

# ---- (3.1) the newest app for a phone: a file of its own next to the manifest
if hasattr(hu, 'fetch_app'):
    PAGE = 'https://github.com/hadesdevls/an-app/releases'

    def newest(serial, signer='b', prefix=b'hades-update-app-1\n', fmt='hades-update-app-signature-1', extra=None, less=None, **more):
        a = {'format': 'hades-update-app-1', 'channel': 'stable', 'serial': serial, 'issued': '2026-12-30T00:00:00Z',
             'app': {'package': 'io.github.hadesdevls.hades', 'version': '1.0', 'code': 3, 'page': PAGE, **more}}
        a.update(extra or {})
        a.pop(less, None)
        data = json.dumps(a).encode()
        SERVED[base + 'hades-app.json'], SERVED[base + 'hades-app.json.sig'] = data, one_sig(signer, prefix, data, fmt)

    TD9 = os.path.join(T, 'app-trust')
    for name in ('hades-app.json', 'hades-app.json.sig'):
        SERVED.pop(base + name, None)
    raises('app: none in the channel', hu.Missing, hu.fetch_app, ch, t, TD9)
    newest(4)
    got = hu.fetch_app(ch, t, TD9)
    check('app: read', got == {'package': 'io.github.hadesdevls.hades', 'version': '1.0', 'code': 3, 'page': PAGE}, got)
    check('app: the same again', hu.fetch_app(ch, t, TD9) == got)
    newest(4, version='1.1')
    raises('app: another one with the serial of the one taken', hu.Untrusted, hu.fetch_app, ch, t, TD9, contains='another one')
    newest(3)
    raises('app: older than the one taken', hu.Untrusted, hu.fetch_app, ch, t, TD9, contains='older')
    newest(5, signer='a')
    raises('app: signed by a key that is not trusted', hu.Untrusted, hu.fetch_app, ch, t, TD9)
    newest(5, prefix=b'hades-update-releases-1\n')
    raises('app: a signature of something else', hu.Untrusted, hu.fetch_app, ch, t, TD9)
    newest(5, fmt='hades-update-signature-1')
    raises('app: a signature file of something else', hu.Untrusted, hu.fetch_app, ch, t, TD9)
    for what, more in (('a page that is not https', dict(page='http://example.invalid/')), ('a page that is a program', dict(page='javascript:1')),
                       ('a page with a name in it', dict(page='https://a:b@example.invalid/')), ('no page', dict(page=None)), ('a version', dict(version='1.0 [B]')),
                       ('a long version', dict(version='1' * 17)), ('no version', dict(version='')), ('a number', dict(code=0)),
                       ('a number too large', dict(code=2100000001)), ('a number that is a text', dict(code='3')), ('true', dict(code=True)),
                       ('a package', dict(package='hades')), ('a package with an order', dict(package='io.github;S.x=y')), ('a field more', dict(sha256='0')),
                       ('another channel', dict(extra=dict(channel='beta'))), ('no date', dict(less='issued')), ('a field more outside', dict(extra=dict(x=1))),
                       ('no app', dict(extra=dict(app=[]))), ('a serial', dict(extra=dict(serial=0))), ('another format', dict(extra=dict(format='hades-update-app-2')))):
        newest(6, **more)
        raises(f'app: {what}', hu.Untrusted, hu.fetch_app, ch, t, TD9)
    SERVED[base + 'hades-app.json'] = b'[' * 5000
    raises('app: larger than it may be, or nothing', hu.ChannelError, hu.fetch_app, ch, t, TD9)
    newest(5)
    SERVED.pop(base + 'hades-app.json.sig')
    raises('app: without its signature', hu.Untrusted, hu.fetch_app, ch, t, TD9)
    newest(5)
    try:
        got = hu.fetch_app(ch, t, TD9)['code'], json.loads(open(os.path.join(TD9, 'app-serial.json'), 'rb').read())['serial']
    except hu.ChannelError as e:
        got = e
    check('app: nothing of those was kept, and a newer one is taken', got == (3, 5), got)
    for name in ('hades-app.json', 'hades-app.json.sig'):
        SERVED.pop(base + name, None)

hu.fetch = real_fetch
shutil.rmtree(T, ignore_errors=True)
print('ALL PASSED' if not FAILS else f'FAILED: {len(FAILS)} checks')
sys.exit(0 if not FAILS else 1)
