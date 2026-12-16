# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# dns_test.py <ipv6 off|on|only> <query log> <a Python without the patch, or -> [quick]: run by the Python of the recipe
# inside the network namespace of dns_test.sh (dns_servers.py answering), with its patch
# Python3-9927-socket-a-lookup-of-both-families-does-not-wait-for-an-ipv6-answer-that-never-comes.patch: the lookup of a
# name for both families (AF_UNSPEC) with the resolution delay of RFC 8305 (_socket._hades_resolution_delay, 50 ms),
# against the same lookup with the delay 0 (the code before: one getaddrinfo()), and against a Python without the patch.
#   - a resolver that never answers AAAA: socket.getaddrinfo(), socket.create_connection() and urllib.request answer at
#     once with the IPv4 address, the same address that the lookup before returns after its timeouts (glibc: 15 s the
#     first time on a thread, 5 s once the resolver of that thread sends one query at a time; 4.5 s at least here);
#   - one that answers both, IPv6 only, a name that does not exist, literals and localhost: the same answer as before,
#     byte for byte, in the same order; IPv4 is never forced (IPv6 only waits for the IPv6 answer);
#   - an AAAA answer 300 ms after the A one: before, both families after 300 ms; now the IPv4 address at once (what the
#     resolution delay is for, measured); in a network of IPv6 alone (no route to the IPv4 address), both families after
#     300 ms, as before;
#   - a family given by the caller, and the delay 0: as before; another value than 0 to 1000 refused; the delay of one
#     interpreter is not another's (concurrent.interpreters);
#   - the queries the DNS server saw: the IPv4 lookup beside the one of both families is one A query more;
#   - lookups on eight threads at once, some whose thread of both families ends before its caller reads it, some after
#     (a late AAAA answer), and some whose thread is still waiting when the test ends: every answer right (with
#     AddressSanitizer in run-python.sh).
# "quick": the checks that the mutants of run-python.sh take out (with IPv6 off: the first three; in a network of IPv6
# alone: the late AAAA answer). Prints "ok:"/"FAIL:" lines, "MEASURE:" lines and "<n> failed".
import _socket
import socket
import subprocess
import sys
import threading
import time
import urllib.request

IPV6, LOG, PLAIN = sys.argv[1], sys.argv[2], sys.argv[3]
QUICK = len(sys.argv) > 4 and sys.argv[4] == 'quick'
PORT = 8080
V4 = [(socket.AF_INET, socket.SOCK_STREAM, 6, '', ('10.77.0.2', PORT))]
failures = 0
serial = 0


def check(ok, what, detail=''):
    global failures
    print('%s: %s%s' % ('ok' if ok else 'FAIL', what, ': ' + detail if detail else ''), flush=True)
    failures += not ok


def name(kind):
    global serial
    serial += 1
    return '%s-%d-%s.test' % (kind, serial, IPV6)


def lookup(host, delay, family=0):
    _socket._hades_resolution_delay = delay
    t0 = time.monotonic()
    try:
        r = socket.getaddrinfo(host, PORT, family, socket.SOCK_STREAM)
    except socket.gaierror as e:
        r = ('gaierror', e.errno)
    return r, time.monotonic() - t0


def timed(fn):
    t0 = time.monotonic()
    try:
        fn()
        err = None
    except OSError as e:
        err = repr(e)
    return err, time.monotonic() - t0


def same(kind, what, family=0, limit=1.0):
    host = name(kind)
    now, t_now = lookup(host, 50, family)
    before, t_before = lookup(host, 0, family)
    print('MEASURE: %s %s: %.3f s now, %.3f s before; %s' % (IPV6, what, t_now, t_before, now), flush=True)
    check(now == before and t_now < limit, 'IPv6 %s, %s: the same answer as before, byte for byte' % (IPV6, what),
          '%r in %.3f s, before %r in %.3f s' % (now, t_now, before, t_before))


def queries(host):
    with open(LOG) as f:
        lines = [l.split() for l in f if l.split()[1] == host]
    return sum(l[2] == 'A' for l in lines), sum(l[2] == 'AAAA' for l in lines)


def done():
    print('%d failed' % failures)
    sys.exit(1 if failures else 0)


# 0. a network of IPv6 alone: no route to the IPv4 address, so the lookup of both families is waited for, as before
if IPV6 == 'only':
    now, t_now = lookup(name('slow6'), 50)
    before, t_before = lookup(name('slow6'), 0)
    print('MEASURE: only AAAA 300 ms late: %.3f s now %s; %.3f s before %s' % (t_now, now, t_before, before),
          flush=True)
    check(now == before and isinstance(now, list) and len(now) == 2 and t_now >= 0.3,
          'IPv6 only, no route to IPv4, AAAA 300 ms after A: both families after 300 ms, as before',
          '%r in %.3f s, before %r in %.3f s' % (now, t_now, before, t_before))
    if not QUICK:
        same('both', 'both answered')
        same('v6only', 'IPv6 only (no forced IPv4)')
        same('nx', 'a name that does not exist')
    done()

# 1. a resolver that never answers AAAA: the IPv4 address at once, with the delay of RFC 8305
host = name('aonly')
now, t_now = lookup(host, 50)
print('MEASURE: %s getaddrinfo, no AAAA answer: %.3f s now; %s' % (IPV6, t_now, now), flush=True)
check(now == V4 and t_now < 2.0, 'IPv6 %s, no AAAA answer: getaddrinfo() gives the IPv4 address at once' % IPV6,
      '%r in %.3f s' % (now, t_now))

# 2. the delay 0: the lookup before, with its wait, and the same address after it
host = name('aonly')
before, t_before = lookup(host, 0)
print('MEASURE: %s getaddrinfo, no AAAA answer: %.3f s with the delay 0; %s' % (IPV6, t_before, before), flush=True)
check(before == V4 and t_before >= 4.5,
      'IPv6 %s, no AAAA answer, the delay 0: as before, the same address after the timeouts' % IPV6,
      '%r in %.3f s' % (before, t_before))

# 3. a resolver that answers both: the same list as before
same('both', 'both answered')
if QUICK:
    done()

# 4. the other answers: the same as before
same('v6only', 'IPv6 only (no forced IPv4)')
same('nx', 'a name that does not exist')
for literal in ('127.0.0.1', '::1', 'localhost'):
    now, t_now = lookup(literal, 50)
    before, t_before = lookup(literal, 0)
    check(now == before, 'IPv6 %s, %s: the same answer as before' % (IPV6, literal), '%r, before %r' % (now, before))
same('both', 'a family given by the caller (AF_INET6)', socket.AF_INET6)
same('both', 'a family given by the caller (AF_INET)', socket.AF_INET)

# 5. an AAAA answer 300 ms after the A one: the IPv4 address at once (measured; before, both families after 300 ms)
host = name('slow6')
now, t_now = lookup(host, 50)
before, t_before = lookup(name('slow6'), 0)
print('MEASURE: %s AAAA 300 ms late: %.3f s now %s; %.3f s before %s' % (IPV6, t_now, now, t_before, before),
      flush=True)
check(now == V4 and t_now < 0.25 and isinstance(before, list) and len(before) == 2 and t_before >= 0.3,
      'IPv6 %s, AAAA 300 ms after A: the IPv4 address once the delay is over; before, both after 300 ms' % IPV6)

# 6. what the DNS server saw: one A query more for the IPv4 lookup beside the one of both families
host = name('both')
lookup(host, 50)
time.sleep(0.2)
a, aaaa = queries(host)
check(a == 2 and aaaa == 1,
      'IPv6 %s: the lookup of both families and the IPv4 one beside it (A twice, AAAA once)' % IPV6,
      '%d A, %d AAAA' % (a, aaaa))
host = name('both')
lookup(host, 0)
time.sleep(0.2)
a, aaaa = queries(host)
check(a == 1 and aaaa == 1, 'IPv6 %s, the delay 0: one A and one AAAA query, as before' % IPV6,
      '%d A, %d AAAA' % (a, aaaa))

# 7. socket.create_connection() and urllib.request, as add-ons connect
for what, fn in (('socket.create_connection()', lambda h: socket.create_connection((h, PORT), timeout=60).close()),
                 ('urllib.request', lambda h: urllib.request.urlopen('http://%s:%d/' % (h, PORT), timeout=60).read())):
    _socket._hades_resolution_delay = 50
    err_now, t_now = timed(lambda: fn(name('aonly')))
    _socket._hades_resolution_delay = 0
    err_before, t_before = timed(lambda: fn(name('aonly')))
    _socket._hades_resolution_delay = 50
    print('MEASURE: %s %s, no AAAA answer: %.3f s now, %.3f s before' % (IPV6, what, t_now, t_before), flush=True)
    check(err_now is None and t_now < 2.0 and err_before is None and t_before >= 4.5,
          'IPv6 %s, %s, no AAAA answer: connected at once; before, after the timeouts' % (IPV6, what),
          '%s %.3f s, before %s %.3f s' % (err_now, t_now, err_before, t_before))

# 8. a value out of range is refused; one interpreter's delay is not another's
_socket._hades_resolution_delay = 5000
try:
    socket.getaddrinfo('127.0.0.1', PORT)
    refused = False
except ValueError:
    refused = True
_socket._hades_resolution_delay = 50
check(refused, '_hades_resolution_delay of 5000 ms: refused (ValueError)')
try:
    from concurrent import interpreters
    other = interpreters.create()
    other.exec('import _socket\n_socket._hades_resolution_delay = 0\n')
    check(_socket._hades_resolution_delay == 50, 'the delay set to 0 in another interpreter: still 50 in this one')
    other.close()
except ImportError as e:
    check(False, 'concurrent.interpreters', repr(e))

# 9. lookups on eight threads at once: answers of both families (the thread of both families ends about when its
# caller reads it), late AAAA answers (it ends after its caller has gone) and no AAAA answer (it is still waiting when
# the test ends)
BOTH = lookup(name('both'), 0)[0]
results = []
results_lock = threading.Lock()


def worker(t):
    for i in range(24):
        kind = ('both', 'both', 'slow6', 'aonly')[i % 4] if i < 20 else 'both'
        try:
            host = '%s-stress-%d-%d-%s.test' % (kind, t, i, IPV6)
            r = socket.getaddrinfo(host, PORT, 0, socket.SOCK_STREAM)
        except socket.gaierror as e:
            r = ('gaierror', e.errno)
        with results_lock:
            results.append((kind, r))


_socket._hades_resolution_delay = 50
t0 = time.monotonic()
workers = [threading.Thread(target=worker, args=(t,)) for t in range(8)]
for w in workers:
    w.start()
for w in workers:
    w.join()
elapsed = time.monotonic() - t0
time.sleep(0.5)
wrong = [(k, r) for k, r in results if r != (BOTH if k == 'both' else V4)]
print('MEASURE: %s %d lookups on 8 threads: %.3f s' % (IPV6, len(results), elapsed), flush=True)
check(len(results) == 192 and not wrong and elapsed < 10,
      'IPv6 %s: 192 lookups on eight threads at once, each answer right' % IPV6,
      '%d answers, %d wrong %r, %.3f s' % (len(results), len(wrong), wrong[:2], elapsed))

# 10. a Python without the patch: the lookup before (IPv6 off only: the same in both)
if PLAIN != '-':
    host = name('aonly')
    code = ('import socket, time\nt0 = time.monotonic()\nr = socket.getaddrinfo(%r, %d, 0, socket.SOCK_STREAM)\n'
            'print(repr(r)); print(time.monotonic() - t0)\n' % (host, PORT))
    out = subprocess.run([PLAIN, '-I', '-c', code], capture_output=True, text=True, timeout=120).stdout.split('\n')
    plain, t_plain = out[0], float(out[1])
    print('MEASURE: %s getaddrinfo, no AAAA answer, a Python without the patch: %.3f s; %s' % (IPV6, t_plain, plain),
          flush=True)
    check(plain == repr(V4) and t_plain >= 4.5,
          'a Python without the patch, no AAAA answer: the same address after the same timeouts as the delay 0',
          '%s in %.3f s' % (plain, t_plain))

done()
