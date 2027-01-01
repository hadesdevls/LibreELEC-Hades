# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# The client of docs/phone-protocol.md (client.py), as an app would be, from finding Hades to being taken off, through the
# porter and Kodi's service (phone_stand_in), in a network of its own (unshare -rn). The announcement is of a small DNS-SD
# responder that is here: the bench has no Avahi. In the same network there are those that lie.
#   client_test.py <hades-web> <phone_stand_in> <folder of the page> <list of its files> <folder for its files>
import hashlib
import json
import os
import socket
import struct
import subprocess
import sys
import threading
import time

import client as C
import phone as P
from phone import Kodi, Refused

porter, stand_in, page, listed, work = sys.argv[1:6]
HOME, OTHER, PORT = '192.168.77.1', '192.168.77.2', 8420
failed = checks = 0


def check(good, what):
    global failed, checks
    checks += 1
    if not good:
        failed += 1
        print('FAIL: ' + what, flush=True)
    return good


def raises(what, why, fn, *args):
    try:
        got = fn(*args)
    except Exception as error:
        return check(isinstance(error, why), '%s: %r' % (what, error))
    return check(False, '%s: %r' % (what, got))


for args in (('link', 'set', 'lo', 'up'), ('link', 'add', 'web0', 'type', 'dummy'), ('addr', 'add', HOME + '/24', 'dev', 'web0'),
             ('addr', 'add', OTHER + '/24', 'dev', 'web0'), ('link', 'set', 'web0', 'multicast', 'on', 'up')):
    subprocess.run(('ip',) + args, check=True)


# ------------------------------------------------------------------------------- who says that there is a Hades
def label(*names):
    return b''.join(bytes([len(n)]) + n for n in names) + b'\0'


TYPE = (b'_hades', b'_tcp', b'local')


def record(name, kind, data):
    return name + struct.pack('>2HIH', kind, 1, 120, len(data)) + data


class Announcer:
    """Answers who asks for _hades._tcp; each part on its own if whole is not, so that the client has to ask for them"""

    def __init__(self):
        self.there, self.whole, self.asked, self.bad = [], True, [], []
        self.s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.s.bind(('224.0.0.251', 5353))
        self.s.setsockopt(socket.IPPROTO_IP, socket.IP_ADD_MEMBERSHIP, socket.inet_aton('224.0.0.251') + socket.inet_aton(HOME))
        self.back = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.back.bind((HOME, 0))
        threading.Thread(target=self.answers, daemon=True).start()

    def answers(self):
        while True:
            packet, who = self.s.recvfrom(9000)
            name, at = C.name_at(packet, 12)
            kind = struct.unpack('>H', packet[at:at + 2])[0]
            self.asked.append((name, kind))
            for bad in self.bad:
                self.back.sendto(bad, who)
            out = []
            for n, (called, address, port) in enumerate(self.there):
                mine, host = label(called.encode(), *TYPE), label(b'box%d' % n, b'local')
                parts = {12: record(label(*TYPE), 12, mine), 33: record(mine, 33, struct.pack('>3H', 0, 0, port) + host),
                         16: record(mine, 16, b'\0'), 1: record(host, 1, socket.inet_aton(address))}
                if kind == 12 and name == tuple(x.decode() for x in TYPE):
                    out += parts.values() if self.whole else [parts[12]]
                elif (kind == 33 and name[0] == called) or (kind == 1 and name[0] == 'box%d' % n):
                    out.append(parts[kind])
            if out:
                self.back.sendto(struct.pack('>6H', 0, 0x8400, 0, len(out), 0, 0) + b''.join(out), who)


says = Announcer()
check(C.find(1.5, HOME) == [] and says.asked, 'find: nothing there, and it was asked for')
says.there = [('Salón', HOME, PORT)]
home = dict(name='Salón', address=HOME, port=PORT, said=[b'\0'])
check(C.find(1, HOME) == [home], 'find: one')
says.whole = False
check(C.find(1.5, HOME) == [dict(home, said=[])], 'find: one that has to be asked for each thing')
says.whole = True
round_ = struct.pack('>6H', 0, 0x8400, 0, 1, 0, 0)
says.bad = [b'', b'\0' * 5, os.urandom(300), round_ + b'\xC0\x0C' + struct.pack('>2HIH', 12, 1, 1, 0), round_ + b'\x3f' + b'a' * 20,
            round_ + label(*TYPE) + struct.pack('>2HIH', 12, 1, 1, 500) + b'\0', struct.pack('>6H', 0, 0x8400, 0, 65535, 0, 0) + b'\0' * 100,
            struct.pack('>6H', 0, 0x8400, 0, 2, 0, 0) + record(label(*TYPE), 12, b'\xC0\xFF') + record(label(b'\xff\xfe'), 1, b'1234')]
check(C.find(1, HOME) == [home], 'find: among packets that are nothing')
says.bad = []

# ------------------------------------------------------------------------------- Hades
listening = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
listening.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
listening.bind((HOME, PORT))
listening.listen(32)
kodi = Kodi(stand_in, os.path.join(work, 'kodi.sock'))
code = 'import os,sys; os.dup2(%d, 3); os.set_inheritable(3, True); os.environ["LISTEN_FDS"]="1"; os.execv(sys.argv[1], sys.argv[1:])' % listening.fileno()
served = subprocess.Popen([sys.executable, '-c', code, porter, os.path.join(work, 'kodi.sock'), page, os.path.join(work, 'no.sock')],
                          pass_fds=[listening.fileno()], stderr=open(os.path.join(work, 'porter.log'), 'ab'))
check(int(kodi.ask('page %s %s' % (listed, page), 'page')) > 100, 'page: its list is not read')
cards = json.dumps({'cards': [{'address': '0c:9d:92:00:00:01', 'on': True, 'cable': True}], 'first': True})
open(os.path.join(work, 'wake'), 'w').write(cards)
kodi.do('give 53 data ' + os.path.join(work, 'wake'))
kodi.do('tell now 1 {"s":"play","title":"Fog","t":0,"at":0,"speed":1,"d":9000}')
kodi.do('tell focus 2 {"window":"Home"}')


def let_in(name, level, code_=True, after=0.5):
    """A client that was let in as the document says, with the number that the TV has too. after: how long the TV takes"""
    c, seen = C.Client(os.path.join(work, name)), []
    secret = kodi.window()

    def yes():
        ask = kodi.expect('ask').split(' ', 3)
        seen.append(ask[1:])
        time.sleep(after)
        kodi.do('answer %s %d' % (ask[0], level))

    t = threading.Thread(target=yes)
    t.start()
    got = c.pair(HOME, PORT, secret if code_ else None, name, seen.append)
    t.join()
    check(got == (level or None) and sorted(map(str, seen)) == sorted(map(str, [seen[0] if isinstance(seen[0], str) else seen[1],
          [seen[0] if isinstance(seen[0], str) else seen[1][0] if isinstance(seen[1], list) else seen[1], 'code' if code_ else 'address', name]])),
          'in: %s, level %s, shown %s' % (name, got, seen))
    return c


c = let_in('ana', 2)
check(os.stat(c.keep).st_mode & 0o777 == 0o600 and c.is_in(), 'in: the key is kept, and nobody else reads it')
no = let_in('nobody', 0, False)
check(not no.is_in() and not os.path.exists(no.keep), 'in: who was told no keeps nothing')
check(not let_in('nobody again', 0, after=0).is_in(), 'in: nor who was told so before it listened')
let_in('at once', 1, after=0)

# ------------------------------------------------------------------------------- what it is told and what it can do
told = c.connect()
check(told['now']['title'] == 'Fog' and told['focus'] == {'window': 'Home'} and told['me']['level'] == 2 and told['me']['name'] == 'ana',
      'told: the first time, all: %s' % told)
can = c.understands()
check(can['protocol'] == 1 and [50, 1] in can['orders'] and [53, 2] in can['orders'] and [160, 4] in can['orders'] and len(can['orders']) > 170 and
      can['page'] == hashlib.sha256(open(listed, 'rb').read()).hexdigest() and 'app' not in can, 'app: what this Hades understands: %s' % str(can)[:200])
check(c.order('app', ('1' * 17, '')) == 'not', 'app: a version that is too long')
raises('app: an order that there is not is how 3.0 says that it does not know this one', Refused, c.order, 250)
check(json.loads(c.order('wake'))['cards'][0]['address'] == '0c:9d:92:00:00:01', 'wake: what turns the PC on')
for op, arg in (('up', None), ('pauseto', 1), ('volumeby', 1), ('volumeto', 30)):
    check(c.order(op, arg) == 'done', 'orders: %s' % op)
check(c.order('settingto' if 'settingto' in P.OPS else 81, ('videoscreen.whitelist', '')) == 'level', 'orders: one that it may not give')

# ------------------------------------------------------------------------------- the files of the page
folder = os.path.join(work, 'page')
there = sorted(os.path.relpath(os.path.join(d, f), page) for d, _, fs in os.walk(page) for f in fs if not f.endswith('.gz'))
check(c.page(folder) == (len(there), len(there)), 'page: all of them')
for name in there:
    check(open(os.path.join(folder, name), 'rb').read() == open(os.path.join(page, name), 'rb').read(), 'page: ' + name)
check(c.page(folder) == (len(there), 0), 'page: none again')
open(os.path.join(folder, 'page.js'), 'a').write('\n// something else')
check(c.page(folder) == (len(there), 1) and open(os.path.join(folder, 'page.js'), 'rb').read() == open(os.path.join(page, 'page.js'), 'rb').read(),
      'page: only the one that is another')
check(c.order('pagefile', len(there)) == 'not', 'page: one after the last')
raises('page: before the first', Refused, c.order, 'pagefile', -1)

# ------------------------------------------------------------------------------- a guest
g = let_in('guest', 1, False)
told = g.connect()
check('focus' not in told or told['focus'] is None, 'guest: it is not told what it may not know')
check(g.order('wake') == 'level' and g.order('up') == 'level' and g.order('pauseto', 0) == 'done', 'guest: what it may do')
check(g.page(folder) == (len(there), 0), 'guest: the page is the same for all')
g.close()

# ------------------------------------------------------------------------------- those that are not it
class Liar(threading.Thread):
    """On the other address: answers as Hades would, and does not have its key"""

    def __init__(self, body):
        super().__init__(daemon=True)
        self.body, self.s = body, socket.create_server((OTHER, PORT))
        self.start()

    def run(self):
        while True:
            link, _ = self.s.accept()
            link.recv(4096)
            link.sendall(b'HTTP/1.1 200 OK\r\nContent-Length: %d\r\nConnection: close\r\n\r\n' % len(self.body) + self.body)
            link.close()


liar = Liar(b'\x11' + os.urandom(16 + 48))
says.there = [('Salón', OTHER, PORT)]
fake = [(x['address'], x['port']) for x in C.find(1, HOME)]
check(fake == [(OTHER, PORT)], 'liar: it is found as any other')
c.close()
c.kept['address'] = '192.168.77.3' # (the router gave the PC another address)
raises('liar: it is not taken for the player', C.NotIt, c.connect, fake)
check(c.is_in(), 'liar: and the key of the player is kept')
for bad in (b'\x1f\x01', b'\x1f\x05', b'', b'\x11'):
    liar.body = bad
    raises('liar: says %s' % bad.hex(), Exception, c.connect, fake)
    check(c.is_in(), 'liar: %s, and the key is kept' % bad.hex())
says.there.append(('Salón (2)', HOME, PORT))
both = [(x['address'], x['port']) for x in C.find(1, HOME)]
check(len(both) == 2 and c.connect(both)['me']['level'] == 2 and c.kept['address'] == HOME, 'moved: found again at another address, past who lies')

# ------------------------------------------------------------------------------- silence, and being taken off
check(c.order('watch', 'now,vol') == 'done', 'watch: only what plays')
kodi.do('tell focus 2 {"window":"Videos"}')
kodi.do('tell now 1 {"s":"pause","title":"Fog"}')
news = c.told(5)
check(news == {'now': {'s': 'pause', 'title': 'Fog'}}, 'watch: %s' % news)
sid = c.phone.sid
c.close()
time.sleep(62)
check(c.order('volumeby', -1) == 'done' and c.phone.sid != sid, 'silence: the session was forgotten, and it began another one by itself')
check(c.phone.state['focus'] == {'window': 'Videos'} and c.phone.state['now']['s'] == 'pause', 'silence: it knows all again')
kodi.do('remove ' + c.phone.id.hex())
told = c.told(5)
while told and 'bye' not in told:
    told = c.told(5)
check(told == {'bye': 'removed'} and not c.is_in() and 'player' not in json.load(open(c.keep)), 'off: told so, and the key is not kept: %s' % told)
raises('off: it does not get in again', Refused, c.phone.hello)

kodi.quit()
served.wait(10)
print('%s: %d failed of %d checks' % ('FAILED' if failed else 'PASSED', failed, checks), flush=True)
sys.exit(failed != 0)
