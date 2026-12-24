# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# What the update client takes from a server (hades_update.py): fetch() and download() against an HTTPS server of this
# test on 127.0.0.1, with a certificate made for it: an answer cut, held back, too long or of another file, one that
# goes on from where it stopped, the redirects that are followed and those that are not. And that each field of a
# manifest, a policy and a list of releases that is not what it must be is refused.
# usage: network_test.py <resources/lib of the add-on>
import base64
import copy
import hashlib
import http.server
import json
import os
import ssl
import subprocess
import sys
import tempfile
import threading
import time
from types import SimpleNamespace as NS

sys.path.insert(0, sys.argv[1])
import hades_update as hu

fails = 0


def check(ok, text):
    global fails
    fails += 0 if ok else 1
    print(('ok: ' if ok else 'FAIL: ') + text)


def error(call, *args, **kw):
    try:
        call(*args, **kw)
    except Exception as e:
        return e
    return None


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'
    script, asked = [], []

    def do_GET(self):
        Handler.asked.append(self.headers.get('Range'))
        self.close_connection = True
        try:
            Handler.script.pop(0)(self)
        except OSError:    # the client left, as some of these must
            pass

    def log_message(self, *args):
        pass


def answer(body=b'', status=200, length=None, cut=None, slow=0, **headers):
    '''An answer: body, of which only cut bytes are sent; length: what it says that it has; slow: seconds a byte.'''
    def send(h):
        h.send_response(status)
        for k, v in headers.items():
            h.send_header(k.replace('_', '-'), v)
        h.send_header('Content-Length', str(len(body) if length is None else length))
        h.end_headers()
        sent = body if cut is None else body[:cut]
        for piece in ([sent[i:i + 1] for i in range(len(sent))] if slow else [sent]):
            h.wfile.write(piece)
            time.sleep(slow)
    return send


# (larger than what Python keeps before it writes)
FILE = bytes(range(256)) * 2048
HALF = len(FILE) // 2


def rest(start=HALF, body=FILE, said=None):
    return answer(body[start:], 206, Content_Range=said or f'bytes {start}-{len(FILE) - 1}/{len(FILE)}')


with tempfile.TemporaryDirectory() as work:
    crt, key = os.path.join(work, 'crt'), os.path.join(work, 'key')
    subprocess.run(['openssl', 'req', '-x509', '-newkey', 'ec', '-pkeyopt', 'ec_paramgen_curve:P-256', '-nodes',
                    '-subj', '/CN=localhost', '-addext', 'subjectAltName=DNS:localhost,IP:127.0.0.1', '-days', '2',
                    '-keyout', key, '-out', crt], check=True, capture_output=True)
    server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler)
    server.handle_error = lambda *a: None
    tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    tls.load_cert_chain(crt, key)
    server.socket = tls.wrap_socket(server.socket, server_side=True)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    port = server.server_address[1]
    ours = ssl.create_default_context(cafile=crt)
    url = f'https://localhost:{port}/hades.tar'
    hu.RETRY_WAITS = (0,)

    # ---- fetch()
    def fetch(*script, limit=64, address=url, context=ours):
        Handler.script[:], Handler.asked[:] = script, []
        got = []
        e = error(lambda: got.append(hu.fetch(address, limit, 10, context)))
        return got[0] if got else e

    def to(where, status=302):
        return answer(status=status, Location=where)

    check(fetch(answer(b'x' * 64)) == b'x' * 64, 'fetch: as many bytes as it may have')
    check(type(fetch(answer(b'x' * 65))) is hu.Untrusted, 'fetch: one more, not taken')
    check(type(fetch(answer(b'x' * 64, cut=10))) is hu.Transient, 'fetch: cut, a later try')
    for status, kind in ((404, hu.Missing), (403, hu.Refused), (408, hu.Transient), (429, hu.Transient),
                         (500, hu.Transient), (599, hu.Transient)):
        e = fetch(answer(status=status))
        check(type(e) is kind and e.detail == f'HTTP {status}', f'fetch: HTTP {status}, {kind.__name__}')
    hu.FETCH_DEADLINE = 0.3
    check(type(fetch(answer(b'x' * 60, slow=0.05))) is hu.Transient, 'fetch: held back, given up')
    hu.FETCH_DEADLINE = 60
    e = fetch(answer(b'x'), context=ssl.create_default_context())
    check(type(e) is hu.ChannelError and 'certificate' in str(e).lower() and not Handler.asked,
          f'fetch: a certificate that is not trusted, nothing asked ({e})')
    check(type(fetch(address=f'http://localhost:{port}/x')) is hu.Refused, 'fetch: an address without TLS')
    check(fetch(to('/other'), answer(b'y')) == b'y', 'redirect: on its own host, followed')
    other = f'https://127.0.0.1:{port}/x'
    e = fetch(to(other), answer(b'y'))
    check(type(e) is hu.Refused and e.detail == '127.0.0.1' and len(Handler.asked) == 1,
          'redirect: to another host, not followed and the host said')
    hosts, asset_port = hu.ASSET_HOSTS, hu.ASSET_PORT
    hu.ASSET_HOSTS, hu.ASSET_PORT = frozenset(('127.0.0.1',)), port
    check(fetch(to(other), answer(b'y')) == b'y', 'redirect: to a host of the files, followed')
    check(type(fetch(to(f'https://127.0.0.1:{port + 1}/x'))) is hu.Refused, 'redirect: to another port of it, not')
    hu.ASSET_HOSTS, hu.ASSET_PORT = hosts, asset_port
    for where in (f'http://localhost:{port}/x', f'https://user@localhost:{port}/x', f'https://:pw@localhost:{port}/x'):
        check(type(fetch(to(where), answer(b'y'))) is hu.Refused and len(Handler.asked) == 1, f'redirect: {where}, not')
    check(type(fetch(*[to(f'/{i}') for i in range(9)])) is hu.Refused and len(Handler.asked) == hu.MAX_REDIRECTS + 1,
          'redirect: on and on, given up')
    base = 'https://github.com/a'
    check(hu.redirect_allowed(base, 'https://release-assets.githubusercontent.com/f?x=1') and
          hu.redirect_allowed(base, 'https://github.com:443/b') and not hu.redirect_allowed(base, 'https://github.com:8/b')
          and not hu.redirect_allowed(base, 'https://example.com/b'), 'redirect: the hosts of GitHub and no other')
    check(not any(map(hu.https_url, (None, 5, 'https://a b/', 'https://a/\x1f', 'https://a/\x7f\n', 'https:///x',
                                     'https://a:port/', 'https://a/' + 'x' * 2048, 'ftp://a/'))) and
          hu.https_url('https://a/b'), 'https_url: what is no address of a file')

    # ---- download()
    temp, final = os.path.join(work, 'temp'), os.path.join(work, 'final')
    part = os.path.join(temp, hu.PART_NAME)
    entry = {'name': 'hades.tar', 'url': url, 'size': len(FILE), 'sha256': hashlib.sha256(FILE).hexdigest()}
    retried = []

    def download(*script, file=entry, **kw):
        Handler.script[:], Handler.asked[:], retried[:] = script, [], []
        for name in (os.listdir(final) if os.path.isdir(final) else ()):
            os.remove(os.path.join(final, name))
        return error(hu.download, file, temp, final, timeout=10, context=ours,
                     retrying=lambda n, wait, e: retried.append(type(e).__name__), **kw)

    def whole():
        return open(os.path.join(final, 'hades.tar'), 'rb').read() == FILE and os.listdir(temp) == []

    def nothing():
        return os.listdir(final) == [] and os.listdir(temp) == []

    def kept(size):
        return os.listdir(final) == [] and os.path.getsize(part) == size

    seen, written = [], []
    os.makedirs(final)
    e = download(answer(FILE), progress=lambda piece, done: seen.append((len(piece), done)), writing=lambda: written.append(1))
    check(e is None and whole() and Handler.asked == [None], f'download: whole, in its place ({e})')
    check(sum(n for n, _ in seen) == seen[-1][1] == len(FILE) and written == [1], 'download: its progress, and when it is written')
    e = download(answer(FILE, cut=HALF), rest())
    check(e is None and whole() and Handler.asked == [None, f'bytes={HALF}-'] and retried == ['Transient'],
          f'download: cut, goes on from there ({Handler.asked})')
    for name, second in (('another part of the file', rest(said=f'bytes 0-{HALF - 1}/{len(FILE)}')),
                         ('another size', rest(said=f'bytes {HALF}-{len(FILE) - 1}/{len(FILE) + 1}')),
                         ('no such part', answer(status=416))):
        e = download(answer(FILE, cut=HALF), second, answer(FILE))
        check(e is None and whole() and Handler.asked == [None, f'bytes={HALF}-', None], f'download: {name}, all of it again')
    e = download(answer(FILE, cut=HALF), answer(FILE))
    check(e is None and whole() and len(Handler.asked) == 2, 'download: a server that sends it whole again')
    e = download(answer(FILE, cut=HALF), rest(body=b'\0' * len(FILE)), answer(FILE))
    check(e is None and whole() and Handler.asked == [None, f'bytes={HALF}-', None] and retried == ['Transient', 'BadFile'],
          'download: a part of another file, all of it again')
    e = download(answer(FILE, cut=HALF), *[rest(body=b'\0' * len(FILE)), answer(b'\0' * len(FILE))])
    check(type(e) is hu.BadFile and nothing(), 'download: and wrong again, refused')
    e = download(answer(status=503), answer(FILE))
    check(e is None and whole() and retried == ['Transient'], 'download: a busy server, once more')
    for name, reply, kind in (('other bytes', answer(b'\0' * len(FILE)), hu.BadFile),
                              ('longer', answer(FILE + b'x'), hu.BadFile), ('shorter', answer(FILE[:-1]), hu.BadFile),
                              ('HTTP 403', answer(status=403), hu.Refused), ('HTTP 404', answer(status=404), hu.Missing),
                              ('HTTP 206 not asked for', rest(0), hu.Refused)):
        e = download(reply, answer(FILE))
        check(type(e) is kind and nothing() and len(Handler.asked) == 1, f'download: {name}, refused and nothing left ({e!r})')
    e = download(answer(FILE, cut=HALF), *[answer(status=500)] * 9)
    check(type(e) is hu.Transient and e.tries == len(Handler.asked) == hu.DOWNLOAD_TRIES and kept(HALF),
          'download: given up, what came is kept')
    e = download(rest())
    check(e is None and whole() and Handler.asked == [f'bytes={HALF}-'], 'download: the next one goes on from it')
    left = []
    download(answer(FILE), cancelled=lambda: left.append(1) or len(left) > 1)
    size = os.path.getsize(part)
    check(0 < size < len(FILE) and os.listdir(final) == [], f'download: cancelled, {size} bytes kept')
    hu.forget_part(temp)
    check(kept(size), 'forget_part: a part of today stays')
    e = download(answer(FILE), file=dict(entry, name='other.tar'))
    check(e is None and Handler.asked == [None], 'download: the part of another file is not used')
    download(answer(FILE, cut=HALF), *[answer(status=500)] * 9)
    hu.forget_part(temp, time.time() + hu.PART_KEEP + 60)
    check(nothing(), 'forget_part: an old one goes')
    download(answer(FILE, cut=HALF), *[answer(status=500)] * 9)
    os.remove(part)
    target = os.path.join(work, 'target')
    open(target, 'wb').write(FILE[:HALF])
    os.symlink(target, part)
    e = download(answer(FILE))
    check(e is None and whole() and Handler.asked == [None] and open(target, 'rb').read() == FILE[:HALF],
          'download: a link in place of the part, not followed')
    hu.STALL_WINDOW = 0.3
    e = download(answer(FILE, slow=0.05), answer(FILE))
    check(e is None and whole() and retried == ['Transient'], 'download: a stalled one, once more')
    hu.STALL_WINDOW = 120

    def swap():
        os.rename(part, part + '.x')
        open(part, 'wb').write(b'\0' * len(FILE))
        os.remove(part + '.x')
    e = download(answer(FILE), writing=swap)
    check(type(e) is hu.ChannelError and nothing(), f'download: another file in its place at the end, not moved ({e!r})')

    def touch():
        with open(part, 'r+b') as f:
            f.write(b'xx')
    e = download(answer(FILE), writing=touch)
    check(type(e) is hu.BadFile and nothing(), f'download: changed on the drive, refused ({e!r})')
    need = hu.room_needed
    hu.room_needed = lambda size: 1 << 60
    e = download(answer(FILE))
    check(type(e) is hu.NoRoom and e.missing > 1 << 59 and not Handler.asked, 'download: no room, nothing asked')
    hu.room_needed = need
    again = []
    e = download(answer(FILE), writing=lambda: again.append(error(hu.download, entry, temp, final)))
    check(e is None and whole() and type(again[0]) is hu.ChannelError, 'download: one at a time')
    server.shutdown()

# ---- the fields of what is signed
SHA = 'a' * 64
TAR = {'name': 'a.tar', 'url': 'https://a/a.tar', 'size': 5, 'sha256': SHA}
RELEASE = {'version': '3.0', 'serial': 7, 'min_serial': 6, 'arch': 'pc', 'notes': 'https://a/n', 'file': TAR}
TIMES = {'issued': time.strftime(hu.TIME_FORMAT, time.gmtime(0)), 'expires': time.strftime(hu.TIME_FORMAT, time.gmtime(9))}
KEYS = [base64.b64encode(bytes([i]) * 32).decode() for i in range(3)]
DOCS = {
    'manifest': (lambda d: hu.parse(d, 'stable', 'pc'),
                 dict(TIMES, format=hu.MANIFEST_FORMAT, channel='stable', serial=3, release=RELEASE)),
    'list': (lambda d: hu.parse_releases(d, 'stable'),
             {'format': hu.RELEASES_FORMAT, 'channel': 'stable', 'serial': 3, 'issued': TIMES['issued'],
              'releases': [dict(RELEASE, image=dict(TAR, name='a.img.gz')),
                           dict(RELEASE, serial=8, file=dict(TAR, name='b.tar'), image=dict(TAR, name='b.img.gz'))]}),
    'policy': (hu.parse_policy, {'format': hu.POLICY_FORMAT, 'serial': 3, 'issued': TIMES['issued'], 'root_keys': KEYS[:1],
                                 'release_keys': KEYS[1:], 'floor': 5, 'revoked': [6, 7]}),
}
ANY = (None, True, 0, -1, 1.5, '', 'x\n', [], {}, 2 ** 60, 'x' * 300, KeyError)
# (the notes may be left out, no floor and nothing revoked are a policy, and a list may be shorter)
FINE = (('notes', KeyError), ('floor', 0), ('revoked', []))
SHORTER = ('releases', 'release_keys', 'revoked')


def places(value, path=()):
    for k, v in (value.items() if isinstance(value, dict) else enumerate(value)):
        yield path + (k,), v
        if isinstance(v, (dict, list)):
            yield from places(v, path + (k,))


def changed(doc, path, new):
    doc = copy.deepcopy(doc)
    at = doc
    for k in path[:-1]:
        at = at[k]
    if new is KeyError:
        del at[path[-1]]
    else:
        at[path[-1]] = new
    return json.dumps(doc).encode()


for name, (parse, doc) in DOCS.items():
    e = error(parse, json.dumps(doc).encode())
    check(e is None, f'{name}: read ({e})')
    n = 0
    for path, value in places(doc):
        for new in ANY:
            if (path[-1], new) in FINE or new is KeyError and len(path) > 1 and path[-2] in SHORTER:
                continue
            if type(error(parse, changed(doc, path, new))) is hu.Untrusted:
                n += 1
            else:
                check(False, f'{name}: {path} = {new!r} is refused')
    for new in (b'[]', b'5', b'{', b'\xff', json.dumps(dict(doc, more=1)).encode(), b'[' * 9000,
                json.dumps(doc).encode()[:-1] + b', "serial": 3}', json.dumps(doc).replace('"serial": 3', '"serial": NaN').encode()):
        n += type(error(parse, new)) is hu.Untrusted or bool(check(False, f'{name}: {new[:40]!r} is refused'))
    check(n > 100, f'{name}: {n} that are not one, refused')
for name, path, new, text in (
        ('manifest', ('expires',), TIMES['issued'], 'it expires when it is issued'),
        ('manifest', ('channel',), 'other', 'of another channel'), ('list', ('channel',), 'other', 'of another channel'),
        ('manifest', ('release', 'arch'), 'other', 'of another computer'),
        ('manifest', ('release', 'min_serial'), 8, 'only over a later one'),
        ('manifest', ('release', 'file', 'name'), '../a.tar', 'a file outside its folder'),
        ('manifest', ('release', 'file', 'url'), 'http://a/a.tar', 'an address without TLS'),
        ('list', ('releases', 1, 'serial'), 7, 'a release twice'),
        ('list', ('releases', 1, 'file', 'name'), 'a.tar', 'the name of a file twice'),
        ('policy', ('release_keys', 1), KEYS[1], 'a key twice'), ('policy', ('release_keys', 1), KEYS[0], 'a root key that signs'),
        ('policy', ('revoked', 1), 6, 'revoked twice')):
    parse, doc = DOCS[name]
    check(type(error(parse, changed(doc, path, new))) is hu.Untrusted, f'{name}: {text}, refused')

# ---- what a manifest gives to this system (its signature: client_test.py)
hu.verify = lambda *a: None
for text, want, running, now, clock, taken, trust in (
        ('newer', hu.OFFER, 6, 8, True, 3, None), ('of this release', hu.CURRENT, 7, 8, True, 3, None),
        ('older', hu.CURRENT, 8, 8, True, 3, None), ('newer, not over this one', hu.REINSTALL, 5, 8, True, 3, None),
        ('below the floor', hu.WITHDRAWN, 6, 8, True, 3, NS(keys={}, floor=8, revoked=())),
        ('revoked', hu.WITHDRAWN, 6, 8, True, 3, NS(keys={}, floor=0, revoked=(7,))),
        ('of its last second', hu.Untrusted, 6, 9, True, 3, None), ('of before another', hu.Untrusted, 6, 8, True, 4, None),
        ('without a clock', hu.NoClock, 6, 8, False, 3, None)):
    got = []
    e = error(lambda: got.append(hu.decide(json.dumps(DOCS['manifest'][1]).encode(), b'', hu.Channel('', 'stable', {}, running),
                                           'pc', now, clock, taken, trust)[1]))
    check((got or [type(e)]) == [want], f'decide: {text}: {want} ({got or e})')

print('ALL PASSED' if not fails else f'FAILED: {fails} checks')
sys.exit(1 if fails else 0)
