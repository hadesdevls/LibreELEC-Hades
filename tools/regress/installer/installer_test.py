# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# installer_test.py <installer.py> <work folder> <folder with the keys of the tree>: the installer for Linux against
# what is not itself. OpenSSL (Ed25519 both ways: signatures of OpenSSL verified by the installer, and the installer's
# test signatures verified by OpenSSL; a SHA256SUMS, a policy and a list of releases signed with keys made by OpenSSL);
# its keys against those of the tree (packages/sysutils/hades-update-channel/keys and roots, and the keys written in
# the installer for Windows, tools/hades-installer/Signature.cs and Download.cs); and its syntax against Python 3.8.
# One line per check ("ok: ..." or "FAIL: ..."), then "ALL PASSED" or "FAILED: <n>".

import ast
import base64
import hashlib
import importlib.util
import json
import os
import re
import subprocess
import sys

SPKI = bytes.fromhex('302a300506032b6570032100')
failed = 0


def check(what, ok):
    global failed
    print(('ok: ' if ok else 'FAIL: ') + what, flush=True)
    failed += 0 if ok else 1


def run(*args, data=None):
    return subprocess.run(args, input=data, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)


def openssl_key(path):
    '''A new Ed25519 key made by OpenSSL at path (PEM), and its 32 bytes.'''
    r = run('openssl', 'genpkey', '-algorithm', 'ed25519', '-out', path)
    if r.returncode:
        raise RuntimeError(r.stdout.decode(errors='replace'))
    der = run('openssl', 'pkey', '-in', path, '-pubout', '-outform', 'DER').stdout
    if len(der) != 44 or not der.startswith(SPKI):
        raise RuntimeError('not an Ed25519 public key: %r' % der)
    return der[12:]


def openssl_sign(key, data, work):
    m = os.path.join(work, 'msg')
    with open(m, 'wb') as f:
        f.write(data)
    r = run('openssl', 'pkeyutl', '-sign', '-rawin', '-inkey', key, '-in', m)
    if r.returncode or len(r.stdout) != 64:
        raise RuntimeError(r.stdout.decode(errors='replace'))
    return r.stdout


def openssl_verify(raw, data, sig, work):
    pub, m, s = (os.path.join(work, n) for n in ('pub.der', 'msg', 'sig'))
    for path, b in ((pub, SPKI + raw), (m, data), (s, sig)):
        with open(path, 'wb') as f:
            f.write(b)
    return run('openssl', 'pkeyutl', '-verify', '-rawin', '-pubin', '-keyform', 'DER', '-inkey', pub, '-in', m,
               '-sigfile', s).returncode == 0


def main(installer, work, keys_dir):
    spec = importlib.util.spec_from_file_location('hades_installer', installer)
    h = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(h)
    os.makedirs(work, exist_ok=True)

    # ---- OpenSSL, both ways
    k1 = os.path.join(work, 'k1.pem')
    raw1 = openssl_key(k1)
    # (no empty message: openssl pkeyutl -rawin of 3.5 refuses one; RFC 8032 test 1, in the self-test, is that case)
    sizes = (1, 2, 31, 32, 33, 63, 64, 65, 100, 127, 128, 129, 255, 256, 1000, 4095, 4096, 65536, 70000)
    good = bad = True
    for n in sizes:
        msg = os.urandom(n)
        sig = openssl_sign(k1, msg, work)
        good &= h.ed25519_verify(raw1, msg, sig)
        s2 = bytearray(sig)
        s2[n % 64] ^= 1 << (n % 8)
        bad &= not h.ed25519_verify(raw1, msg, bytes(s2)) and not h.ed25519_verify(raw1, msg + b'x', sig)
    check(f'signatures made by OpenSSL ({len(sizes)} messages of 1 to 70000 bytes) are verified by the installer', good)
    check('... and with one bit of the signature changed, or a byte more of the message, they are refused', bad)
    good = bad = True
    for n in sizes[:12]:
        seed, msg = os.urandom(32), os.urandom(n)
        sig = h.test_sign(seed, msg)
        pub = h.test_public_key(seed)
        good &= openssl_verify(pub, msg, sig, work) and h.ed25519_verify(pub, msg, sig)
        bad &= not openssl_verify(pub, msg + b'x', sig, work)
    check('signatures made by the installer\'s test signer are verified by OpenSSL (so its test vectors are real ones)', good)
    check('... and OpenSSL refuses them for another message', bad)

    # ---- a SHA256SUMS, a policy and a list of releases signed with keys made by OpenSSL
    d = os.path.join(work, 'release')
    os.makedirs(d, exist_ok=True)
    image = os.path.join(d, 'LibreELEC-Hades-9.9.9-Generic.x86_64.img.gz')
    with open(image, 'wb') as f:
        f.write(b'an image\n')
    digest = hashlib.sha256(b'an image\n').hexdigest()
    sums = f'{digest}  {os.path.basename(image)}\n'.encode()
    with open(os.path.join(d, 'SHA256SUMS'), 'wb') as f:
        f.write(sums)
    sig = openssl_sign(k1, b'hades-sha256sums-1\n' + sums, work)
    with open(os.path.join(d, 'SHA256SUMS.sig'), 'w') as f:
        f.write(json.dumps({'format': 'hades-sha256sums-signature-1', 'key': h.key_id(raw1),
                            'signature': base64.b64encode(sig).decode()}) + '\n')
    c = h.check_sums(image, digest, [raw1])
    check(f'a SHA256SUMS signed by OpenSSL, in the format of the publication, verifies the image ({c.why})',
          c.result == h.VERIFIED)
    c = h.check_sums(image, digest, list(h.key_map(h.RELEASE_KEYS).values()))
    check('... and not with the keys of LibreELEC Hades', c.result == h.NO_MATCH and c.what == 'OtherKey')
    r1, r2, rel = (os.path.join(work, n) for n in ('root1.pem', 'root2.pem', 'rel.pem'))
    raw_r1, raw_r2, raw_rel = openssl_key(r1), openssl_key(r2), openssl_key(rel)
    b64 = lambda raw: base64.b64encode(raw).decode()
    policy = json.dumps({'format': 'hades-update-policy-1', 'serial': 3, 'issued': '2026-12-09T00:00:00Z',
                         'root_keys': [b64(raw_r1), b64(raw_r2)], 'release_keys': [b64(raw_rel)], 'floor': 5,
                         'revoked': [7]}).encode()
    psig = json.dumps({'format': 'hades-update-policy-signature-1', 'signatures': [
        {'key': h.key_id(raw), 'signature': b64(openssl_sign(k, b'hades-update-policy-1\n' + policy, work))}
        for raw, k in ((raw_r1, r1), (raw_r2, r2))]}).encode()
    t = h.accept_policy(policy, psig, {h.key_id(raw_r1): raw_r1})
    check('a policy signed by two root keys made by OpenSSL is taken (its release key, floor 5, release 7 revoked)',
          list(t.keys.values()) == [raw_rel] and t.floor == 5 and t.revoked == {7})
    entry = lambda v, s: {'version': v, 'serial': s, 'min_serial': 1, 'arch': 'Generic.x86_64',
                          'file': {'name': f'LibreELEC-Hades-{v}-Generic.x86_64.tar', 'url': 'https://github.com/a.tar',
                                   'size': 1, 'sha256': '0' * 64},
                          'image': {'name': f'LibreELEC-Hades-{v}-Generic.x86_64.img.gz',
                                    'url': 'https://github.com/a.img.gz', 'size': 1, 'sha256': '1' * 64}}
    catalog = json.dumps({'format': 'hades-update-releases-1', 'channel': 'stable', 'serial': 1,
                          'issued': '2026-12-09T00:00:00Z',
                          'releases': [entry('3.0', 9), entry('2.9', 7), entry('2.0', 4)]}).encode()
    csig = json.dumps({'format': 'hades-update-releases-signature-1', 'key': h.key_id(raw_rel),
                       'signature': b64(openssl_sign(rel, b'hades-update-releases-1\n' + catalog, work))}).encode()
    h.verify_one(catalog, csig, t.keys, h.RELEASES_PREFIX, h.RELEASES_SIGNATURE_FORMAT, h.RELEASES_MAX, 'list')
    offered = [r['version'] for r in h.choices(h.parse_releases(catalog), t)]
    check(f'a list of releases signed by OpenSSL is read, and offered without the releases that the policy withdraws: {offered}',
          offered == ['3.0'])

    # ---- the keys against the tree
    out = run(sys.executable, '-I', installer, '--keys').stdout.decode().split('\n')
    mine = {'release': [l.split()[1] for l in out if l.startswith('release ')],
            'root': [l.split()[1] for l in out if l.startswith('root ')]}

    def pub_files(folder):
        keys = []
        for name in sorted(os.listdir(folder)):
            if name.endswith('.pub'):
                for line in open(os.path.join(folder, name)):
                    if line.startswith('ed25519 '):
                        keys.append(line.split()[1])
        return keys

    tree = {'release': pub_files(os.path.join(keys_dir, 'keys')), 'root': pub_files(os.path.join(keys_dir, 'roots'))}
    check(f'the release keys of the installer are those of the tree, in their order ({len(tree["release"])})',
          mine['release'] == tree['release'] and len(tree['release']) >= 1)
    check(f'the root keys of the installer are those of the tree ({len(tree["root"])})',
          mine['root'] == tree['root'] and len(tree['root']) >= 1)
    cs = open(os.path.join(keys_dir, 'Signature.cs'), encoding='utf-8').read()
    m = re.search(r'static readonly string\[\] Pinned = \{([^}]*)\}', cs)
    windows = re.findall(r'"([A-Za-z0-9+/=]{44})"', m.group(1)) if m else []
    check('the installer for Windows has the same release keys', windows == mine['release'])
    cs = open(os.path.join(keys_dir, 'Download.cs'), encoding='utf-8').read()
    m = re.search(r'static readonly string\[\] PinnedRoots = \{([^}]*)\}', cs)
    windows = re.findall(r'"([A-Za-z0-9+/=]{44})"', m.group(1)) if m else []
    check('... and the same root keys', windows == mine['root'])

    # ---- the drawings of its window (that of the appearance has none there: the installer for Windows takes it from Windows)
    cs = open(os.path.join(keys_dir, 'Parts.cs'), encoding='utf-8').read()
    windows = dict(re.findall(r'\{ "([a-z]+)", "([A-Z][^"]*)" \}', cs))
    other = [n for n, strokes in h.ICONS.items() if n != 'light' and windows.get(n) != strokes]
    check(f'the drawings of its bar at the side are those of the installer for Windows ({len(h.ICONS) - 1}) {other or ""}',
          not other and len(h.ICONS) == 5)

    # ---- Python 3.8
    text = open(installer, encoding='utf-8').read()
    try:
        ast.parse(text, feature_version=(3, 8))
        check('the grammar is that of Python 3.8', True)
    except SyntaxError as e:
        check(f'the grammar is that of Python 3.8 ({e})', False)
    newer = re.findall(r'\.removeprefix\(|\.removesuffix\(|(?:import|from) zoneinfo\b|\bzoneinfo\.[A-Za-z_]|\bgraphlib\b|\btomllib\b|itertools\.pairwise|'
                       r'\.bit_count\(|functools\.cache\b|\bExceptionGroup\b|\bTypeAlias\b|asyncio\.TaskGroup|'
                       r'\bdatetime\.UTC\b|\bkw_only\b|\bstrict=True\b|\bhashlib\.file_digest\b', text)
    check(f'no call of the standard library that is newer than Python 3.8 ({newer})', not newer)
    print('ALL PASSED' if failed == 0 else f'FAILED: {failed}')
    return 0 if failed == 0 else 1


if __name__ == '__main__':
    sys.exit(main(*sys.argv[1:4]))
