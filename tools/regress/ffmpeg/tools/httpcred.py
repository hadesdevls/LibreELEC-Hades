#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# httpcred.py <ffprobe> <ffmpeg> <work> [<requests.tsv of a run without the patches>]: ffmpeg-9994 (the Authorization
# and Cookie fields of FFmpeg's custom headers only to the origin they were given for, and what the HLS and DASH
# demuxers open under it) with that ffprobe. It must run in a network namespace of its own with only the loopback
# up (unshare -rn, then "ip link set lo up"): it serves HTTP, and HTTPS on the same ports (a TLS handshake is told by
# its first byte), on 127.0.0.1:80, 127.0.0.1:443, 127.0.0.1:8080 and 127.0.0.2:80, the media that <ffmpeg> makes
# into <work>, and reads each scenario with ffprobe -headers. The path of every URL says what its server must get:
# /<scenario>/<ac|c|n>/<file, or go?to=<URL>, a 302 to that URL> (ac: Authorization and Cookie, c: Cookie only,
# n: neither), and X-Test: 1 always, unchanged. A scenario is "ok: ..." or "FAIL: ..." (a request with other fields,
# one that should have been made and was not, a file not found, other packets than the media has, ffprobe failing or
# a report of AddressSanitizer). With the requests of a run without the patches, those that get the credentials must
# be byte for byte the same (request line and header fields). Last line: ALL PASSED or SOME FAILED; the requests are
# in <work>/requests.tsv.
import hashlib
import http.server
import os
import re
import shutil
import socket
import socketserver
import ssl
import subprocess
import sys
import threading
import urllib.parse

FFPROBE, FFMPEG, WORK = sys.argv[1:4]
BEFORE = sys.argv[4] if len(sys.argv) > 4 else None
ROOT = os.path.join(WORK, 'root')
LISTEN = [('127.0.0.1', 80), ('127.0.0.1', 443), ('127.0.0.1', 8080), ('127.0.0.2', 80)]
KEY, IV = '000102030405060708090a0b0c0d0e0f', '0f0e0d0c0b0a09080706050403020100'
# the custom headers: field names in other case than their usual one
H = 'authorization: Bearer t\r\nCOOKIE: c=1\r\nX-Test: 1\r\n'
A, A80, A8080, B = 'http://127.0.0.1', 'http://127.0.0.1:80', 'http://127.0.0.1:8080', 'http://127.0.0.2'
AS, AS443, ATLS80 = 'https://127.0.0.1', 'https://127.0.0.1:443', 'https://127.0.0.1:80'
TYPES = {'.m3u8': 'application/vnd.apple.mpegurl', '.mpd': 'application/dash+xml', '.ts': 'video/mp2t'}
COLUMNS = ('scen', 'want', 'where', 'method', 'path', 'range', 'conn', 'status', 'auth', 'cookie', 'xtest', 'head')
lock = threading.Lock()
requests = []
TLS = None


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'

    def log_message(self, *args):
        pass

    def do_GET(self):
        self.answer(True)

    def do_HEAD(self):
        self.answer(False)

    def answer(self, body):
        host, port = self.server.server_address[:2]
        where = '%s:%d%s' % (host, port, '/tls' if isinstance(self.connection, ssl.SSLSocket) else '')
        parts = self.path.split('/', 3)
        scen, want, rest = (parts[1], parts[2], parts[3]) if len(parts) == 4 else ('-', '-', self.path)
        head = self.raw_requestline + b''.join(('%s: %s\r\n' % (k, v)).encode('latin-1')
                                               for k, v in self.headers.raw_items())
        status, data, fields, name = 404, b'', {}, rest.split('?', 1)[0]
        if rest.startswith('go?'):
            status, fields = 302, {'Location': urllib.parse.parse_qs(rest[3:]).get('to', [''])[0]}
        elif name and '..' not in name:
            for d in (os.path.join(ROOT, scen), os.path.join(ROOT, 'common')):
                if os.path.isfile(os.path.join(d, name)):
                    with open(os.path.join(d, name), 'rb') as f:
                        data = f.read()
                    status = 200
                    break
        rng = self.headers.get('Range', '')
        if status == 200:
            fields = {'Content-Type': TYPES.get(os.path.splitext(name)[1], 'application/octet-stream'),
                      'Accept-Ranges': 'bytes'}
            m = re.fullmatch(r'bytes=(\d+)-(\d*)', rng)
            if m and int(m.group(1)) >= len(data):
                status, fields, data = 416, {'Content-Range': 'bytes */%d' % len(data)}, b''
            elif m:
                start, end = int(m.group(1)), min(int(m.group(2) or len(data) - 1), len(data) - 1)
                status, fields['Content-Range'], data = 206, 'bytes %d-%d/%d' % (start, end, len(data)), data[start:end + 1]
        with lock:
            requests.append({'scen': scen, 'want': want, 'where': where, 'method': self.command, 'path': self.path,
                             'range': rng or '-', 'conn': str(self.client_address[1]), 'status': str(status),
                             'auth': self.headers.get('Authorization'), 'cookie': self.headers.get('Cookie'),
                             'xtest': self.headers.get('X-Test'), 'head': hashlib.sha256(head).hexdigest()[:16]})
        self.send_response(status)
        for k, v in fields.items():
            self.send_header(k, v)
        self.send_header('Content-Length', str(len(data)))
        self.end_headers()
        if body and data:
            self.wfile.write(data)


class Server(socketserver.ThreadingMixIn, http.server.HTTPServer):
    daemon_threads = True
    allow_reuse_address = True

    def server_bind(self):
        socketserver.TCPServer.server_bind(self)
        self.server_name, self.server_port = self.server_address[:2]

    def get_request(self):
        sock, addr = self.socket.accept()
        sock.settimeout(20)
        try:
            first = sock.recv(1, socket.MSG_PEEK)
        except OSError:
            first = b''
        if first == b'\x16':
            sock = TLS.wrap_socket(sock, server_side=True)
        return sock, addr


def run(cmd):
    return subprocess.run(cmd, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          timeout=120, check=False)


def go(base, s, want, to):
    return '%s/%s/%s/go?to=%s' % (base, s, want, urllib.parse.quote(to, safe=''))


def at(base, s, want, name):
    return '%s/%s/%s/%s' % (base, s, want, name)


def media(*segments, key=None):
    t = '#EXTM3U\n#EXT-X-VERSION:3\n#EXT-X-TARGETDURATION:1\n#EXT-X-MEDIA-SEQUENCE:0\n'
    if key:
        t += '#EXT-X-KEY:METHOD=AES-128,URI="%s",IV=0x%s\n' % (key, IV)
    return t + ''.join('#EXTINF:1.0,\n%s\n' % s for s in segments) + '#EXT-X-ENDLIST\n'


def master(*variants):
    return '#EXTM3U\n' + ''.join('#EXT-X-STREAM-INF:BANDWIDTH=%d\n%s\n' % (100000 * (i + 1), v)
                                 for i, v in enumerate(variants))


def mpd(*segments):
    return ('<?xml version="1.0" encoding="UTF-8"?>\n<MPD xmlns="urn:mpeg:dash:schema:mpd:2011" type="static" '
            'mediaPresentationDuration="PT2S" minBufferTime="PT1S" profiles="urn:mpeg:dash:profile:full:2011">\n'
            ' <Period start="PT0S" duration="PT2S">\n  <AdaptationSet contentType="video" mimeType="video/mp2t">\n'
            '   <Representation id="v" bandwidth="200000" width="160" height="120">\n'
            '    <SegmentList timescale="1" duration="1">\n' +
            ''.join('     <SegmentURL media="%s"/>\n' % s for s in segments) +
            '    </SegmentList>\n   </Representation>\n  </AdaptationSet>\n </Period>\n</MPD>\n')


def R(where, method, path):
    """a request that must be made: where (address:port[/tls]), method and the start of its path"""
    return '^%s %s %s' % (re.escape(where), method, re.escape(path))


A1, B1 = '127.0.0.1:80', '127.0.0.2:80'
# name, what, URL, headers, other options, files of the scenario, requests that must be made, packets (a: the
# media of the plain file, s: both segments, None: some), requests that must share a connection
SCENARIOS = [
    ('P1', 'the same origin, its default port written', go(A, 'P1', 'ac', at(A80, 'P1', 'ac', 'a.ts')), H, [], {},
     [R(A1, 'GET', '/P1/ac/go?'), R(A1, 'GET', '/P1/ac/a.ts')], 'a', None),
    ('P2', 'a redirect to another host', go(A, 'P2', 'ac', at(B, 'P2', 'n', 'a.ts')), H, [], {},
     [R(A1, 'GET', '/P2/ac/go?'), R(B1, 'GET', '/P2/n/a.ts')], 'a', None),
    ('P3', 'a redirect to another port', go(A, 'P3', 'ac', at(A8080, 'P3', 'n', 'a.ts')), H, [], {},
     [R('127.0.0.1:8080', 'GET', '/P3/n/a.ts')], 'a', None),
    ('P4', 'a redirect to another scheme on the same host and port', go(A80, 'P4', 'ac', at(ATLS80, 'P4', 'n', 'a.ts')),
     H, ['-tls_verify', '0'], {}, [R('127.0.0.1:80/tls', 'GET', '/P4/n/a.ts')], 'a', None),
    ('P5', 'a redirect to another host that redirects back to the origin',
     go(A, 'P5', 'ac', go(B, 'P5', 'n', at(A, 'P5', 'ac', 'a.ts'))), H, [], {},
     [R(B1, 'GET', '/P5/n/go?'), R(A1, 'GET', '/P5/ac/a.ts')], 'a', None),
    ('P6', 'HTTPS, the same origin, its default port written', go(AS, 'P6', 'ac', at(AS443, 'P6', 'ac', 'a.ts')), H,
     ['-tls_verify', '0'], {}, [R('127.0.0.1:443/tls', 'GET', '/P6/ac/a.ts')], 'a', None),
    ('P7', 'the same origin, the host in other case',
     go('http://LOCALHOST', 'P7', 'ac', at('http://localhost:80', 'P7', 'ac', 'a.ts')), H, [], {},
     [R(A1, 'GET', '/P7/ac/a.ts')], 'a', None),
    ('P8', 'the cookies option without a domain (bound to the first host), a redirect to another host',
     go(A, 'P8', 'c', at(B, 'P8', 'n', 'a.ts')), 'X-Test: 1\r\n', ['-cookies', 'c=1; path=/'], {},
     [R(A1, 'GET', '/P8/c/go?'), R(B1, 'GET', '/P8/n/a.ts')], 'a', None),
    ('P8D', 'the cookies option with the domain of the origin, a redirect to another host',
     go(A, 'P8D', 'c', at(B, 'P8D', 'n', 'a.ts')), 'X-Test: 1\r\n', ['-cookies', 'c=1; path=/; domain=127.0.0.1'], {},
     [R(A1, 'GET', '/P8D/c/go?'), R(B1, 'GET', '/P8D/n/a.ts')], 'a', None),
    ('P9', 'a seek after a redirect to another host', go(A, 'P9', 'ac', at(B, 'P9', 'n', 'a.ts')), H,
     ['-read_intervals', '4%+#5'], {}, ['^127\\.0\\.0\\.2:80 GET /P9/n/a\\.ts range=bytes=[1-9]'], None, None),
    ('P10', 'the headers that Kodi makes of "|cookie=c=1&!X-Test=1", a redirect to another host',
     go(A, 'P10', 'c', at(B, 'P10', 'n', 'a.ts')), 'cookie: c=1\r\nX-Test: 1\r\n', [], {},
     [R(A1, 'GET', '/P10/c/go?'), R(B1, 'GET', '/P10/n/a.ts')], 'a', None),
    ('P11', 'an Authorization field folded on two lines, a redirect to another host',
     go(A, 'P11', 'ac', at(B, 'P11', 'n', 'a.ts')), 'X-Test: 1\r\nAuthorization: Bearer\r\n\tt\r\nCookie: c=1\r\n', [],
     {}, [R(A1, 'GET', '/P11/ac/go?'), R(B1, 'GET', '/P11/n/a.ts')], 'a', None),
    ('H1', 'HLS: a master playlist that redirects to another host, AES-128 segments and their key there',
     go(A, 'H1', 'ac', at(B, 'H1', 'n', 'master.m3u8')), H, [],
     {'master.m3u8': master('v.m3u8'), 'v.m3u8': media('e0.ts', 'e1.ts', key='key.bin')},
     [R(B1, 'GET', '/H1/n/master.m3u8'), R(B1, 'GET', '/H1/n/v.m3u8'), R(B1, 'GET', '/H1/n/key.bin'),
      R(B1, 'GET', '/H1/n/e0.ts'), R(B1, 'GET', '/H1/n/e1.ts')], 's', None),
    ('H2', 'HLS: a variant playlist that redirects to another host, a segment and the key back on the origin',
     at(A, 'H2', 'ac', 'master.m3u8'), H, [],
     {'master.m3u8': master(go(A, 'H2', 'ac', at(B, 'H2', 'n', 'v.m3u8'))),
      'v.m3u8': media('e0.ts', at(A, 'H2', 'ac', 'e1.ts'), key=at(A, 'H2', 'ac', 'key.bin'))},
     [R(A1, 'GET', '/H2/ac/go?'), R(B1, 'GET', '/H2/n/v.m3u8'), R(A1, 'GET', '/H2/ac/key.bin'),
      R(B1, 'GET', '/H2/n/e0.ts'), R(A1, 'GET', '/H2/ac/e1.ts')], 's', None),
    ('H3', 'HLS: a variant playlist on another host without a redirect (as before)',
     at(A, 'H3', 'ac', 'master.m3u8'), H, [],
     {'master.m3u8': master(at(B, 'H3', 'ac', 'v.m3u8')), 'v.m3u8': media('s0.ts', 's1.ts')},
     [R(B1, 'GET', '/H3/ac/v.m3u8'), R(B1, 'GET', '/H3/ac/s0.ts'), R(B1, 'GET', '/H3/ac/s1.ts')], 's', None),
    ('H4', 'HLS: a media playlist that redirects to another host',
     go(A, 'H4', 'ac', at(B, 'H4', 'n', 'v.m3u8')), H, [], {'v.m3u8': media('s0.ts', 's1.ts')},
     [R(B1, 'GET', '/H4/n/v.m3u8'), R(B1, 'GET', '/H4/n/s0.ts'), R(B1, 'GET', '/H4/n/s1.ts')], 's', None),
    ('H5', 'HLS: a variant playlist that redirects to another host, then one listed there, on the same connection',
     at(A, 'H5', 'ac', 'master.m3u8'), H, [],
     {'master.m3u8': master(go(A, 'H5', 'ac', at(B, 'H5', 'n', 'v1.m3u8')), at(B, 'H5', 'ac', 'v2.m3u8')),
      'v1.m3u8': media('s0.ts'), 'v2.m3u8': media('s1.ts')},
     [R(B1, 'GET', '/H5/n/v1.m3u8'), R(B1, 'GET', '/H5/ac/v2.m3u8'), R(B1, 'GET', '/H5/n/s0.ts'),
      R(B1, 'GET', '/H5/ac/s1.ts')], 's', ('/H5/n/v1.m3u8', '/H5/ac/v2.m3u8')),
    ('D1', 'DASH: a manifest that redirects to another host',
     go(A, 'D1', 'ac', at(B, 'D1', 'n', 'm.mpd')), H, [], {'m.mpd': mpd('s0.ts', 's1.ts')},
     [R(B1, 'GET', '/D1/n/m.mpd'), R(B1, 'GET', '/D1/n/s0.ts'), R(B1, 'GET', '/D1/n/s1.ts')], 's', None),
    ('D2', 'DASH: a manifest that lists a segment on another host, without a redirect (as before)',
     at(A, 'D2', 'ac', 'm.mpd'), H, [], {'m.mpd': mpd('s0.ts', at(B, 'D2', 'ac', 's1.ts'))},
     [R(A1, 'GET', '/D2/ac/s0.ts'), R(B1, 'GET', '/D2/ac/s1.ts')], 's', None),
]


def probe(args, log):
    """ffprobe on args: exit status (None if it did not end), packets, the first report of AddressSanitizer"""
    cmd = [FFPROBE, '-hide_banner', '-v', 'verbose'] + args + ['-show_entries', 'packet=stream_index', '-of', 'csv=p=0']
    with open(log, 'wb') as err:
        try:
            r = subprocess.run(cmd, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=err, timeout=60, check=False)
        except subprocess.TimeoutExpired:
            return None, 0, None
    with open(log, encoding='utf-8', errors='replace') as f:
        san = next((l.strip() for l in f if 'ERROR: AddressSanitizer' in l or 'runtime error:' in l), None)
    return r.returncode, len([l for l in r.stdout.splitlines() if l.strip()]), san


def line(r):
    return '%s %s %s range=%s' % (r['where'], r['method'], r['path'], r['range'])


def judge(name, required, want_packets, conn, rc, n, san):
    bad = []
    if rc is None:
        bad.append('ffprobe did not end in 60 s')
    elif rc != 0:
        bad.append('ffprobe exit %d' % rc)
    if san:
        bad.append('AddressSanitizer: %s' % san[:120])
    if n == 0 or (want_packets is not None and n != want_packets):
        bad.append('%d packets where %s are expected' % (n, want_packets if want_packets is not None else 'some'))
    mine = [r for r in requests if r['scen'] == name]
    for r in mine:
        if r['status'] == '404':
            bad.append('not found: %s' % line(r))
        got = ('a' if r['auth'] is not None else '') + ('c' if r['cookie'] is not None else '')
        if got != r['want'].replace('n', ''):
            bad.append('%s: %s where %s are due' % (line(r), 'Authorization and Cookie' if got == 'ac' else
                       'Authorization' if got == 'a' else 'Cookie' if got == 'c' else 'no credentials',
                       {'ac': 'Authorization and Cookie', 'c': 'Cookie only', 'n': 'none'}.get(r['want'], '?')))
        if r['xtest'] != '1':
            bad.append('%s: X-Test %r' % (line(r), r['xtest']))
    for pat in required:
        if not any(re.search(pat, line(r)) for r in mine):
            bad.append('no request /%s/' % pat)
    if conn:
        got = [{r['conn'] for r in mine if r['path'] == p} for p in conn]
        if not all(len(g) == 1 for g in got) or len(set.union(*got)) != 1:
            bad.append('%s not on one connection: %s' % (' and '.join(conn), got))
    return bad, len(mine)


def compare(before):
    """the requests that get the credentials, byte for byte against those of a run without the patches"""
    def heads(rows):
        return sorted((r['scen'], r['where'], r['method'], r['path'], r['range'], r['head'])
                      for r in rows if r['want'] in ('ac', 'c'))
    with open(before, encoding='utf-8') as f:
        old = heads(dict(zip(COLUMNS, l.rstrip('\n').split('\t'))) for l in f if l.strip())
    new = heads(requests)
    if not old:
        return 'FAIL: no requests in %s' % before
    if old == new:
        return 'ok: the %d requests that get the credentials are byte for byte those without the patches' % len(new)
    diff = sorted(set(old) ^ set(new))
    return 'FAIL: the requests that get the credentials differ from those without the patches (%d and %d): %s' % (
        len(new), len(old), ' '.join(map(str, diff[:2])))


def main():
    global TLS
    shutil.rmtree(WORK, ignore_errors=True)
    common = os.path.join(ROOT, 'common')
    os.makedirs(common)
    steps = [['openssl', 'req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-days', '2', '-subj', '/CN=127.0.0.1',
              '-addext', 'subjectAltName=IP:127.0.0.1,IP:127.0.0.2,DNS:localhost',
              '-keyout', os.path.join(WORK, 'key.pem'), '-out', os.path.join(WORK, 'cert.pem')]]
    for name, size, rate, duration, offset in (('a.ts', '320x240', '2M', 6, 0), ('s0.ts', '160x120', '200k', 1, 0),
                                               ('s1.ts', '160x120', '200k', 1, 1)):
        steps.append([FFMPEG, '-nostdin', '-v', 'error', '-f', 'lavfi', '-i',
                      'testsrc=size=%s:rate=25:duration=%d' % (size, duration), '-c:v', 'mpeg2video', '-b:v', rate,
                      '-output_ts_offset', str(offset), '-f', 'mpegts', os.path.join(common, name)])
    for i in '01':
        steps.append(['openssl', 'enc', '-aes-128-cbc', '-K', KEY, '-iv', IV, '-in', os.path.join(common, 's%s.ts' % i),
                      '-out', os.path.join(common, 'e%s.ts' % i)])
    for s in steps:
        r = run(s)
        if r.returncode != 0:
            print('FAIL: %s: exit %d: %s' % (os.path.basename(s[0]), r.returncode, r.stdout.decode(errors='replace')[-300:]))
            print('SOME FAILED')
            return 1
    with open(os.path.join(common, 'key.bin'), 'wb') as f:
        f.write(bytes.fromhex(KEY))
    TLS = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    TLS.load_cert_chain(os.path.join(WORK, 'cert.pem'), os.path.join(WORK, 'key.pem'))
    servers = []
    for address in LISTEN:
        s = Server(address, Handler)
        threading.Thread(target=s.serve_forever, daemon=True).start()
        servers.append(s)
    count = {}
    for name in ('a', 's0', 's1'):
        rc, count[name], _ = probe(['file:' + os.path.join(common, name + '.ts')], os.path.join(WORK, name + '.log'))
        if rc != 0 or count[name] == 0:
            print('FAIL: the packets of %s.ts: exit %s, %d packets' % (name, rc, count[name]))
            print('SOME FAILED')
            return 1
    packets = {'a': count['a'], 's': count['s0'] + count['s1'], None: None}
    fail = 0
    for name, what, url, headers, options, files, required, want, conn in SCENARIOS:
        os.makedirs(os.path.join(ROOT, name))
        for f, text in files.items():
            with open(os.path.join(ROOT, name, f), 'w', encoding='utf-8') as out:
                out.write(text)
        rc, n, san = probe(['-headers', headers] + options + [url], os.path.join(WORK, name + '.log'))
        bad, made = judge(name, required, packets[want], conn, rc, n, san)
        if bad:
            fail += 1
            print('FAIL: %s %s: %s' % (name, what, '; '.join(bad[:3])))
        else:
            print('ok: %s %s: %d requests, the credentials where they are due; %d packets' % (name, what, made, n))
    with lock, open(os.path.join(WORK, 'requests.tsv'), 'w', encoding='utf-8') as f:
        for r in requests:
            f.write('\t'.join(str(r[c]) if r[c] is not None else '-' for c in COLUMNS[:8]) + '\t' +
                    '\t'.join('-' if r[c] is None else 'y' for c in ('auth', 'cookie')) + '\t' +
                    str(r['xtest']) + '\t' + r['head'] + '\n')
    if BEFORE:
        verdict = compare(BEFORE)
        print(verdict)
        fail += verdict.startswith('FAIL')
    for s in servers:
        s.shutdown()
    print('%d scenarios, %d requests' % (len(SCENARIOS), len(requests)))
    print('ALL PASSED' if fail == 0 else 'SOME FAILED')
    return 0 if fail == 0 else 1


if __name__ == '__main__':
    sys.exit(main())
