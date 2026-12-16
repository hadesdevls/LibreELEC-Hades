# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# dns_servers.py <ready file> <query log> <ipv4 address or "-"> <ipv6 address or "-">: inside the network namespace of
# dns_test.sh, a DNS server on 127.0.0.1:53 (UDP) and an HTTP server on <ipv4>:8080 and on [<ipv6>]:8080, until killed.
# The DNS server answers by the first label of the name (each test asks a name of its own, so nothing is cached
# anywhere), whichever addresses the namespace has:
#   aonly-*   A 10.77.0.2; an AAAA query is never answered (a resolver that does not answer IPv6 queries)
#   both-*    A 10.77.0.2 and AAAA 2001:db8:77::2 at once
#   v6only-*  AAAA 2001:db8:77::2; A answered with no address (NOERROR, no data)
#   slow6-*   A at once; AAAA after 300 ms
#   nx-*      NXDOMAIN
# Every query is written to the log: "<seconds> <name> <A|AAAA|type>".
import http.server
import socket
import socketserver
import struct
import sys
import threading
import time

READY, LOG, IPV4, IPV6 = sys.argv[1:5]
A_ADDR, AAAA_ADDR = socket.inet_aton('10.77.0.2'), socket.inet_pton(socket.AF_INET6, '2001:db8:77::2')
log_lock = threading.Lock()
start = time.monotonic()


def parse(q):
    ident, flags, qd = struct.unpack('>HHH', q[:6])
    at, labels = 12, []
    while q[at]:
        n = q[at]
        labels.append(q[at + 1:at + 1 + n].decode('ascii', 'replace'))
        at += 1 + n
    qtype, qclass = struct.unpack('>HH', q[at + 1:at + 5])
    return ident, flags, q[12:at + 5], '.'.join(labels), qtype


def answer(ident, flags, question, rcode, rrs):
    head = struct.pack('>HHHHHH', ident, 0x8180 | (flags & 0x0100) | rcode, 1, len(rrs), 0, 0)
    body = b''.join(struct.pack('>HHHIH', 0xC00C, t, 1, 0, len(d)) + d for t, d in rrs)
    return head + question + body


def serve_dns(sock):
    while True:
        q, peer = sock.recvfrom(512)
        try:
            ident, flags, question, name, qtype = parse(q)
        except (IndexError, struct.error):
            continue
        kind = name.split('-', 1)[0]
        with log_lock, open(LOG, 'a') as f:
            f.write('%.3f %s %s\n' % (time.monotonic() - start, name, {1: 'A', 28: 'AAAA'}.get(qtype, qtype)))
        reply = None
        if kind == 'nx':
            reply = answer(ident, flags, question, 3, [])
        elif qtype == 1:
            reply = answer(ident, flags, question, 0, [] if kind == 'v6only' else [(1, A_ADDR)])
        elif qtype == 28:
            if kind == 'aonly':
                continue
            reply = answer(ident, flags, question, 0, [(28, AAAA_ADDR)])
            if kind == 'slow6':
                threading.Timer(0.3, sock.sendto, (reply, peer)).start()
                continue
        else:
            reply = answer(ident, flags, question, 0, [])
        sock.sendto(reply, peer)


class Page(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        self.send_response(200)
        self.send_header('Content-Length', '2')
        self.end_headers()
        self.wfile.write(b'ok')

    def log_message(self, *args):
        pass


class Http6(socketserver.ThreadingMixIn, http.server.HTTPServer):
    address_family = socket.AF_INET6
    daemon_threads = True


class Http4(socketserver.ThreadingMixIn, http.server.HTTPServer):
    daemon_threads = True


dns = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
dns.bind(('127.0.0.1', 53))
threading.Thread(target=serve_dns, args=(dns,), daemon=True).start()
servers = []
if IPV4 != '-':
    servers.append(Http4((IPV4, 8080), Page))
if IPV6 != '-':
    servers.append(Http6((IPV6, 8080), Page))
for s in servers:
    threading.Thread(target=s.serve_forever, daemon=True).start()
open(READY, 'w').write('ready\n')
threading.Event().wait()
