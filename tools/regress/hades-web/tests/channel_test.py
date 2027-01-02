# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# The channel of the page for a phone against phones of another reading of its description (phone.py): letting one in,
# with the code and with the address, and everything that has to go wrong; orders by permission and window; what a
# phone is told; messages played back, changed, cut, out of order; every order there is, with each permission; what is
# long and files; the keys for home automation; a phone taken off; the end of a permission.
# Usage: channel_test.py <phone_stand_in> <work folder>. "FAIL: ..." for each check that fails; "PASSED: 0 failed".
import json
import os
import struct
import sys
import time

import phone as P
from phone import Kodi, Line, Phone, Refused

program, work = map(os.path.abspath, sys.argv[1:3])
# The private work directory may be longer than a Unix socket address.
# Keep data paths absolute and bind both clients in the same directory.
os.chdir(work)
failed = checks = 0


def check(good, what):
    global failed, checks
    checks += 1
    if not good:
        failed += 1
        print('FAIL: ' + what, flush=True)


def refused(why, what, f, *args):
    try:
        f(*args)
        check(False, what + ': taken')
    except Refused as e:
        check(str(e) == why, '%s: refused as "%s", not "%s"' % (what, e, why))
    except P.InvalidTag:
        check(why == 'tag', what + ': an answer that is not Kodi\'s')
    except (AssertionError, ValueError) as e:
        check(False, '%s: taken, and answered with something else (%r)' % (what, e))


def rest():
    """Until as many handshakes at once are taken as at the start"""
    time.sleep(4.1)


def news(p):
    """The next thing it is told that is not a pulse"""
    told = {}
    while told == {}:
        told = p.told()
    return told


def reached(kodi):
    """The orders that reached Kodi and nobody looked at, all that were given before this"""
    kodi.do('left')
    got = [x for x in kodi.lines if x.startswith('order')]
    kodi.lines[:] = []
    return got


def let_in(kodi, way, level, name='A phone', scanned=True, phone=None):
    p = phone or Phone(way, name)
    secret = kodi.window()
    p.meet(secret if scanned else None)
    number = p.compare()
    ask = kodi.expect('ask').split(' ', 3)
    check(ask[1] == number and ask[2] == ('code' if scanned else 'address') and ask[3] == name, 'let in: asked %s' % ask)
    check(p.told() == {'asked': True}, 'let in: told that it is asked about')
    kodi.do('answer %s %d' % (ask[0], level))
    check(kodi.expect('in') is not None, 'let in: the TV is told so')
    check(p.wait_in() == level, 'let in: with level %d' % level)
    return p


T = 1768000000
DAY = 86400
kodi = Kodi(program, 'kodi.sock')
line = Line(kodi.path)
kodi.do('time %d' % T)

# ------------------------------------------------------------------------------- letting a phone in
stranger = Phone(line)
refused('closed', 'in: nobody at the TV, with a code', stranger.meet, os.urandom(16))
refused('closed', 'in: nobody at the TV, with the address', stranger.meet)
stranger.kodi = P.raw(P.X25519PrivateKey.generate().public_key())
refused('unknown', 'in: hello of a phone that is not known', stranger.hello)

ana = let_in(kodi, line, 2, 'Ana')
check(kodi.ask('left', 'left') == '0', 'in: the window stays open after a phone came in')
refused('closed', 'in: a second phone in the same window', Phone(line).meet, os.urandom(16))
kodi.lines[:] = []
ana.hello()
kodi.do('left')
check(not [x for x in kodi.lines if x.startswith('came')], 'in: a hello alone, that anybody may play back, is nobody who came')
ana.listen()
told = ana.told()
check(kodi.expect('came') == '2 Ana', 'in: the TV is told who came in with a key that it knows')
check(told == {'me': {'level': 2, 'name': 'Ana'}}, 'in: told %s' % told)
check(abs(ana.clock - time.monotonic() * 1000) < 1000, 'in: the clock of what it is told')
bea = let_in(kodi, line, 1, 'Bea', scanned=False)
bea.hello()
bea.listen()
told = bea.told()
check(told == {'me': {'level': 1, 'name': 'Bea', 'until': T + DAY}}, 'in: a guest is told when it ends: %s' % told)

secret = kodi.window()
refused('closed', 'in: the code of another TV', Phone(line).meet, os.urandom(16))
again = kodi.window()
refused('closed', 'in: the code of the window before', Phone(line).meet, secret)
p = Phone(line)
p.meet(again)
check(p.compare() == kodi.expect('ask').split()[1], 'in: the last code')
told = p.told()  # (it listens by now: what comes next is not a matter of who is faster)
kodi.do('nowindow')
check(told == {'asked': True} and p.told() == {'bye': 'no'} and p.told() is False, 'in: closed from the TV')
check(kodi.expect('gone', 0.3) is None, 'in: closed from the TV, and told so to the TV')

kodi.window()
p = Phone(line)
p.meet()
p.compare()
serial = kodi.expect('ask').split()[0]
told = p.told()  # (it listens by now)
kodi.do('answer %d 4' % (int(serial) + 1))
check(told == {'asked': True} and p.told(0.3) is None, 'in: the answer about another phone')
check(kodi.expect('out') is not None, 'in: the answer about another phone counts for the TV')
kodi.do('answer %s 0' % serial)
check(p.wait_in() is None, 'in: no')
p.kodi = p.found
refused('unknown', 'in: hello after a no', p.hello)
kodi.do('answer %s 4' % serial)
refused('unknown', 'in: a yes after the no', p.hello)

# two at once: the code goes before the address, and the first of a kind before the second
secret = kodi.window()
first, second = Phone(line, 'First'), Phone(line, 'Second')
first.meet()
first.compare()
check(kodi.expect('ask').endswith('address First'), 'in: the first one that wrote the address')
refused('closed', 'in: a second one that wrote the address', second.meet)
second.meet(secret)
second.compare()
second.told()
ask = kodi.expect('ask')
check(ask.endswith('code Second'), 'in: the one with the code takes its place')
check(first.told() == {'asked': True} and first.told() == {'bye': 'no'}, 'in: the one before is told')
refused('closed', 'in: another one with the code', Phone(line).meet, secret)
kodi.do('answer %s 3' % ask.split()[0])
check(second.wait_in() == 3 and kodi.expect('in') is not None, 'in: the one with the code gets in')

# two that begin together: the first that says its name is the one
kodi.window()
first, second = Phone(line, 'First'), Phone(line, 'Second')
refused('closed', 'in: one that began before the first one said its name', second.meet, None, None,
        lambda t, m: (first.meet() if t == 2 else None, m)[1])
first.compare()
check(kodi.expect('ask').endswith('address First') and kodi.expect('ask', 0.3) is None, 'in: the first one goes on')
kodi.do('nowindow')

# half way
kodi.window()
p = Phone(line)
p.meet()
p.compare()
kodi.expect('ask')
p.stream.close()
check(kodi.expect('gone') is not None and kodi.ask('left', 'left') == '0', 'in: a phone that goes away before the answer')

# somebody in the middle: everything that is changed is seen; whoever does all of it again has another number
for turn in (0, 1, 2):
    rest()
    for at in (0, 31, 40, 60, -1):
        secret = kodi.window()
        for s in (secret, None):
            p = Phone(line)
            harmed = []

            def harm(t, m, turn=turn, at=at):
                if t != turn or at >= len(m):
                    return m
                harmed.append(t)
                m = bytearray(m)
                m[at] ^= 1
                return bytes(m)
            try:
                p.meet(s, tamper=harm)
                p.compare()
                check(not harmed, 'middle: byte %d of message %d changed is not seen' % (at, turn))
            except (Refused, P.InvalidTag, ValueError, AssertionError):
                check(True, '')
rest()
kodi.lines[:] = []
kodi.window()
victim, middle = Phone(line, 'Victim'), Phone(line, 'Victim')
middle.meet()
number = middle.compare()
check(kodi.expect('ask').split()[1] == number, 'middle: the number of the TV is the one of who is in the middle')
# (against the phone it plays Kodi, and has to say its commitment before it knows the phone's nonce)
numbers = set()
for i in range(200):
    numbers.add(P.mac(os.urandom(32), b'hades-web number', os.urandom(32), os.urandom(32))[:3])
check(len(numbers) > 190, 'middle: numbers that do not repeat')
kodi.do('nowindow')

# (who is in the middle would try nonces until the number is the one that it wants)
kodi.window()
p = Phone(line)
p.meet()
p.compare()
kodi.expect('ask')
refused('form', 'middle: a second nonce for another number', lambda: p.result(line.call(p.seal(5, b'\xF0' + os.urandom(32))), 0))
check(kodi.expect('ask', 0.3) is None, 'middle: asked about again, with another number')
kodi.do('nowindow')

kodi.window()
p = Phone(line)
p.meet()
p.commitment = bytes(32)
try:
    p.compare()
    check(False, 'middle: a nonce that is not the one Kodi was committed to')
except ValueError:
    check(True, '')
kodi.expect('ask')
kodi.do('nowindow')

for name, shown in ((b'\xff\xfe', ''), ('[COLOR red]x[/COLOR]', 'COLOR redx/COLOR'), ('a' * 256, 'a' * 24), ('', '')):
    kodi.window()
    p = Phone(line)
    p.meet(name=name)
    p.compare()
    ask = kodi.expect('ask')
    check(ask.split(' ', 3)[3:] == ([shown] if shown else []), 'in: the name %r is shown as "%s"' % (name, ask))
    kodi.do('nowindow')
rest()
kodi.window()
refused('form', 'in: a name that is too long', Phone(line).meet, None, 'a' * 257)
kodi.do('nowindow')

# ------------------------------------------------------------------------------- orders
check(ana.order('up') == 'done' and kodi.expect('order') == '1 0  2 done', 'orders: up')
kodi.do('left')
check(not [x for x in kodi.lines if x.startswith('came')], 'orders: who is in already does not come in again')
check(ana.order('seekby', -30) == 'done' and kodi.expect('order') == '18 -30  2 done', 'orders: a number')
kodi.do('front 10025,10103 keyboard')
check(ana.order('text', 'Zoë 🎬') == 'done' and kodi.expect('order') == '48 0 %s 2 done' % 'Zoë 🎬'.encode().hex(), 'orders: a text')
kodi.do('front 10025')
check(ana.order('text', 'x') == 'nothing', 'orders: a text that is not asked for')
for front, result in (('10000', 'done'), ('10040', 'window'), ('10004,10103 keyboard', 'window'), ('13000', 'done'),
                      ('10000,10140', 'window'), ('10000,10100 system', 'window'), ('10000,10200', 'question'), ('10999', 'window')):
    kodi.do('front ' + front)
    check(ana.order('ok') == result, 'orders: OK with %s in front' % front)
    check(ana.order('back') == ('question' if result == 'question' else 'done'), 'orders: back with %s in front' % front)
    kodi.expect('order')
    kodi.expect('order')
kodi.do('front 10000')
reached(kodi)
for op in ('up', 'ok', 'home', 'back', 'stop'):
    check(bea.order(op) == 'level', 'orders: a guest and ' + op)
check(bea.order('text', 'x') == 'level' and bea.order('seekto', 5) == 'level', 'orders: a guest writes or seeks')
check(not reached(kodi), 'orders: what a phone may not do reaches Kodi')
check(bea.order('playpause') == 'done' and bea.order('volumeby', 2) == 'done' and bea.order('mute') == 'done', 'orders: a guest')
check(len(reached(kodi)) == 3, 'orders: those of a guest that reach Kodi')
for bad in (b'', b'\0', b'\x01\0', b'\x12', b'\x12\0\0\0', b'\x12\0\0\0\0\0', b'\x21\x65\0\0\0', b'\x30\xff', b'\x30a\nb', b'\xF0' + bytes(32),
            b'\xF2', b'\x30' + b'a' * 2049, b'\x7f'):
    refused('form', 'orders: %r' % bad[:8], lambda: ana.result(line.call(ana.seal(5, bad)), 0))
check(not reached(kodi), 'orders: something that is not one reaches Kodi')
open(os.path.join(work, 'cover'), 'wb').write(os.urandom(40000))
kodi.do('cover ' + os.path.join(work, 'cover'))
check(bea.order('cover') == open(os.path.join(work, 'cover'), 'rb').read(), 'orders: the picture of what plays')

# (a page that only shows something is not somebody who does something: the TV is not looked at more often for it)
def looks(op, for_=2.5):
    first, end = int(kodi.ask('looked', 'looked')), time.monotonic() + for_
    while time.monotonic() < end:
        if op:
            bea.order(op)
        time.sleep(.05)
    return int(kodi.ask('looked', 'looked')) - first


time.sleep(5.2)
calm = [looks(None), looks('cover')]
check(calm[1] <= calm[0] + 1, 'orders: the TV is looked at %d times while a page looks, and %d while it does not' % (calm[1], calm[0]))
check(looks('mute') > 2 * calm[0] + 2, 'orders: and more often while a finger does something')
kodi.lines[:] = []

# at once
kodi.do('hold')
boxes = [ana.seal(5, ana.message('up')) for i in range(6)]
exchanges = [line.send(1, b) for b in boxes]
late = line.take(exchanges[4])
check(late and ana.result(late[1], ana.n - 2) == 'busy', 'orders: a fifth one while four wait')
line.take(exchanges[5])
ana.answers += 1
kodi.do('free')
for i in range(4):
    got = line.take(exchanges[i])
    check(got and ana.result(got[1], ana.n - 6 + i) == 'done', 'orders: the ones that waited')
kodi.do('hold')
n = ana.n
waits = line.send(1, ana.seal(5, ana.message('up')))
time.sleep(0.1)
kodi.do('remove ' + ana.id.hex())
kodi.do('free')
got = line.take(waits)
check(got and got[1] == bytes([31, 5]), 'orders: an answer for a phone that was taken off')
kodi.lines[:] = []
ana = let_in(kodi, line, 2, 'Ana', phone=ana)
ana.hello()
ana.stream = ana.listen()
ana.told()

# ------------------------------------------------------------------------------- played back, changed, cut
kodi.lines[:] = []
box = ana.seal(5, ana.message('up'))
check(ana.result(line.call(box), ana.n - 1) == 'done', 'again: once')
for i in range(3):
    check(line.call(box) == bytes([31, 5]), 'again: the same order is taken twice')
older, newer = ana.seal(5, ana.message('down')), ana.seal(5, ana.message('left'))
check(ana.result(line.call(newer), ana.n - 1) == 'done' and line.call(older) == bytes([31, 5]), 'again: out of order')
box = ana.seal(5, ana.message('right'))
taken = 0
for i in range(len(box)):
    harmed = bytearray(box)
    harmed[i] ^= 1 << (i % 8)
    taken += line.call(bytes(harmed))[0] != 31
    taken += line.call(box[:i])[0] != 31
check(not taken, 'again: %d orders that were changed or cut are taken' % taken)
check(line.call(box + b'\0') == bytes([31, 5]), 'again: an order with something after it')
orders = [x for x in kodi.lines if x.startswith('order')]
check(len(orders) == 2, 'again: %d orders reached Kodi, not 2' % len(orders))
check(ana.result(line.call(box), ana.n - 1) == 'done', 'again: the order itself, after all of it')
listen = bytearray(ana.seal(5, b''))
listen[0] = 6
refused('session', 'again: an order as if it were LISTEN', lambda: P.LineStream(line, line.send(2, bytes(listen))).part())
box = ana.seal(6, b'')
box = b'\x05' + box[1:]
check(line.call(box) == bytes([31, 5]), 'again: LISTEN as if it were an order')
# one session's message in another
other = Phone(line)
other.own, other.kodi = ana.own, ana.kodi
other.hello()
box = bytearray(other.seal(5, other.message('up')))
box[1:17] = ana.sid
check(line.call(bytes(box)) == bytes([31, 5]), 'again: an order of another session')
# the first message of a session, again: it opens nothing, and throws nobody out
hello = ana.hello_box()
answers = [line.call(hello) for i in range(8)]
check(all(a[0] == 17 for a in answers) and len(set(answers)) == 8, 'again: a hello played back')
check(ana.order('up') == 'done', 'again: a hello played back throws the phone out')
big = b'\xff' + os.urandom(65535)  # (a first byte that is no kind of message)
check(line.call(big) == bytes([31, 4]) and line.call(b'\x05' + big[1:]) == bytes([31, 5]) and line.call(b'\x04' + big[1:]) == bytes([31, 4]),
      'again: 64 KB of anything')
for junk in (b'', b'\x01', b'\x01\0\0', b'\x09\0\0\0\0', struct.pack('<BI', 1, 0) + b'x', struct.pack('<BI', 3, 99999), struct.pack('<BI', 7, 5)):
    if junk:
        line.s.send(junk)
check(ana.order('up') == 'done', 'again: packets of the porter that are not packets')
rest()
got = [line.call(b'\x01' + os.urandom(16) + os.urandom(48)) for i in range(60)]
check(all(g == bytes([31, 1]) for g in got), 'again: phones that do not exist')
got = [line.call(hello)[0] for i in range(60)]
check(got.count(17) in range(5, 25), 'again: %d of 60 hellos at once are worked on' % got.count(17))
other = Phone(line)
other.own, other.kodi = bea.own, bea.kodi
try:
    other.hello()
    good = other.order('playpause') == 'done'
except Refused:
    good = False
check(good, 'again: the hellos of a phone played back keep another one out')
secret = kodi.window()
junk = [line.call(b'\x03' + os.urandom(32)) for i in range(60)]
wrong = [line.call(b'\x02' + os.urandom(48)) for i in range(60)]
check(sum(j[0] == 18 for j in junk) in range(5, 25) and all(w == bytes([31, 2]) for w in wrong),
      'again: those who write the address: %s' % junk[-1])
try:
    Phone(line).meet(secret)
    good = True
except Refused:
    good = False
check(good, 'again: those who write the address, or have another code, keep out who has the code')
kodi.do('nowindow')
kodi.lines[:] = []
rest()

# ------------------------------------------------------------------------------- what it is told
ana = let_in(kodi, line, 2, 'Ana', phone=ana)
ana.hello()
ana.stream = ana.listen()
ana.told()
kodi.do('tell now 1 {"title":"Primera luz","t":5}')
kodi.do('tell focus 2 {"text":"Películas"}')
check(ana.told() == {'now': {'title': 'Primera luz', 't': 5}} and ana.told() == {'focus': {'text': 'Películas'}}, 'told: each change')
check(news(bea) == {'now': {'title': 'Primera luz', 't': 5}} and bea.told(0.5) is None, 'told: a guest, only what it may know')
kodi.do('tell now 1 {"title":"Primera luz","t":5}')
check(ana.told(0.5) is None, 'told: nothing changed')
kodi.do('level %s 1' % ana.id.hex())
told = ana.told()
ends = told['me'].pop('until', 0)
check(told == {'me': {'level': 1, 'name': 'Ana'}, 'focus': None} and T + DAY <= ends < T + DAY + 3600,
      'told: with less permission: %s, until %d' % (told, ends))
check(ana.order('up') == 'level', 'told: with less permission it does less at once')
kodi.do('name %s Ana B. ' % ana.id.hex())
check(ana.told() == {'me': {'level': 1, 'name': 'Ana B.', 'until': ends}} and '|' in kodi.ask('phones', 'phones'), 'told: another name')
kodi.do('level %s 4' % ana.id.hex())
told = ana.told()
check(told and told['me']['level'] == 4 and told['focus'] == {'text': 'Películas'}, 'told: with more')
kodi.do('tellmore focus 2 {"needs":3} 3 {"needs":3,"text":"A name"}')
check(ana.told() == {'focus': {'needs': 3, 'text': 'A name'}}, 'told: what is in a window that it may use')
kodi.do('level %s 2' % ana.id.hex())
told = ana.told()
check(told and told.get('me', {}).get('level') == 2 and told.get('focus') == {'needs': 3}, 'told: what is in a window that it may not use: %s' % told)
kodi.do('level %s 4' % ana.id.hex())
told = ana.told()
check(told and told.get('me', {}).get('level') == 4 and told.get('focus') == {'needs': 3, 'text': 'A name'}, 'told: what is in it, with more permission: %s' % told)
# more than goes in a packet of the porter: in several, and one that does not go in any is not told
names = ['next', 'now', 'pic', 'set', 'tracks']
for name in names:
    kodi.do('tell %s 1 {"n":"%s"}' % (name, name + 'x' * 40000))
    check(ana.told() == {name: {'n': name + 'x' * 40000}}, 'told: a long part: ' + name)
ana.stream, sizes, told = ana.listen(), [], {}
take = line.take
line.take = lambda *a: (lambda got: (sizes.append(len(got[1]) if got else 0), got)[1])(take(*a))
while not set(names) <= set(told):
    try:
        more = ana.told(1)
    except (AssertionError, ValueError):  # (cut)
        more = None
    if not more:
        break
    told.update(more)
line.take = take
check(sorted(told) == sorted([*names, 'focus', 'me']) and all(told[n] == {'n': n + 'x' * 40000} for n in names), 'told: long parts, all of them')
check(len(sizes) > 1 and max(sizes) <= 65536, 'told: in packets of %s bytes' % sizes)
kodi.do('tell tracks 1 {"n":"%s"}' % ('x' * 70000))
check(ana.told() == {'tracks': None} and ana.order('up') == 'done', 'told: a part that does not go in a packet')
kodi.do('tell pic 1 ')
check(ana.told() == {'pic': None}, 'told: a part of nothing')
for name in names[:1] + names[2:]:
    kodi.do('tell %s 1 null' % name)
    news(ana)
kodi.do('tell now 1 {"title":"Primera luz","t":5}')
kodi.do('tell focus 2 {"text":"Películas"}')
news(ana), news(ana)
while bea.told(0.5):  # (all of that too)
    pass
bea.stream = bea.listen()
bea.told()
ana.stream = ana.listen()
told = ana.told()
check(sorted(told) == sorted(['focus', 'me', *names]), 'told: all of it, to one that listens again')
t0 = time.monotonic()
pulse = ana.told(12)
check(pulse == {} and 9 < time.monotonic() - t0 < 11.5, 'told: a pulse each 10 s')

# ------------------------------------------------------------------------------- only some of it, for a phone that shows nothing else
kodi.lines[:] = []
kodi.do('tell vol 1 {"level":40}')
check(news(ana) == {'vol': {'level': 40}}, 'watch: before it asks, all')
check(ana.order('watch', 'now,vol,of-another-version') == 'done' and not reached(kodi), 'watch: it is taken, and is nothing for Kodi')
check(ana.told(0.5) is None, 'watch: nothing that it has is told again')
kodi.do('tell focus 2 {"text":"Series"}')
kodi.do('tell pic 1 {"n":1}')
check(ana.told(0.5) is None, 'watch: what it does not want')
kodi.do('tell now 1 {"title":"Fog","t":7}')
check(ana.told() == {'now': {'title': 'Fog', 't': 7}}, 'watch: what it wants')
check(ana.order('up') == 'done' and ana.order('playpause') == 'done', 'watch: it is an order of what is told, and of nothing else')
t0 = time.monotonic()
check(ana.told(20) is None, 'watch: no pulse after 10 s: nothing to wake up a phone for')
pulse = ana.told(14)
check(pulse == {} and 29 < time.monotonic() - t0 < 31.5, 'watch: a pulse each 30 s: %s after %.1f' % (pulse, time.monotonic() - t0))
kodi.do('level %s 1' % ana.id.hex())
told = ana.told()
check(sorted(told) == ['me'] and told['me']['level'] == 1, 'watch: what it may do is always told: %s' % told)
check(ana.order('watch', 'focus,now') == 'done' and ana.told(0.5) is None, 'watch: what it may not know is not told because it asks: %s' % ana.state.get('focus'))
kodi.do('level %s 4' % ana.id.hex())
told = ana.told()
check(sorted(told) == ['focus', 'me'], 'watch: and with more permission it is: %s' % sorted(told))
check(ana.order('watch', '') == 'done', 'watch: all again')
told = ana.told()
check(sorted(told) == sorted(set(['pic', 'vol', *names]) - {'now'}) and told['pic'] == {'n': 1}, 'watch: all that it was not told, whole: %s' % sorted(told))
check(ana.order('watch', ',,,' + 'x,' * 1000) == 'done' and ana.order('watch', '') == 'done', 'watch: names of nothing')
refused('form', 'watch: a list that is too long', lambda: ana.order('watch', 'x' * 2049))
refused('form', 'watch: a list that is not text', lambda: ana.order('watch', b'\xff'))
while ana.told(0.5):
    pass
# (another session of the same phone is told all: it is of the session that asks)
two = Phone(line)
two.own, two.kodi = ana.own, ana.kodi
two.hello()
check(two.order('watch', 'now') == 'done', 'watch: before it listens')
two.listen()
check(sorted(two.told()) == ['me', 'now'], 'watch: from the first thing that it is told')
kodi.do('tell vol 1 {"level":41}')
check(news(ana) == {'vol': {'level': 41}} and two.told(0.5) is None, 'watch: one page of a phone and not the other')
check(two.order('watch', '') == 'done' and 'vol' in two.told(), 'watch: ... until it asks for all')

# ------------------------------------------------------------------------------- taken off
kodi.lines[:] = []
two.listen()
check('me' in two.told() and ana.order('up') == 'done', 'off: two pages of the same phone')
three = Phone(line)
three.own, three.kodi = ana.own, ana.kodi
three.hello()
three.listen()
three.told()
gone = [p for p in (ana, two) if p.told(0.5) == {'bye': 'other'}]
check(len(gone) == 1, 'off: a third page takes the place of one')
t0 = time.monotonic()
kodi.do('remove ' + ana.id.hex())
stay = two if gone and gone[0] is ana else ana
check(stay.told() == {'bye': 'removed'} and stay.told() is False and time.monotonic() - t0 < 1, 'off: a phone taken off, within a second')
check(three.told() == {'bye': 'removed'}, 'off: its other page')
refused('session', 'off: an order of a phone taken off', stay.order, 'up')
refused('unknown', 'off: its hello', stay.hello)
check(ana.id.hex() not in kodi.ask('phones', 'phones') and P.raw(ana.own.public_key()).hex() not in kodi.ask('phones', 'phones'),
      'off: it is still in the file')
leaves = let_in(kodi, line, 3, 'Leaves')
leaves.hello()
check(leaves.order(0xF1) == 'done', 'off: a phone that leaves by itself')
refused('unknown', 'off: its hello after it left', leaves.hello)

# ------------------------------------------------------------------------------- every order there is, by permission
# (what each one needs, written again from the design and not read from Orders.h: who sees, who uses, who changes the
# picture and the sound, who administers)
NEEDS = {}
for level, codes in ((1, (16, 21, 32, 33, 34, 50, 51, 52, 54, 64, 65, 67, 112, 113, 114, 117, 121, 123, 124, 125)),
                     (2, (*range(1, 16), 17, 18, 19, 20, 22, 48, 49, 53, *range(96, 102), 103, 104, 106, 115, 116, 118, 119, 120, 122, 187, 189, 192, 215, 217, 226, 236, *range(24, 28))),
                     (3, (23, *range(28, 32), 41, 42, 43, 66, *range(80, 88), 102, *range(128, 157), *range(168, 181), 188, 190, 191, 194, *range(200, 205), *range(210, 215), 216, 218, *range(219, 226), 230, 231, 233, 234, 235, 239)),
                     (4, (105, *range(160, 168), 184, 185, 186, 193, *range(35, 41)))):
    NEEDS.update(dict.fromkeys(codes, level))
rest()
those = {level: let_in(kodi, line, level, 'Level %d' % level) for level in (1, 2, 3, 4)}
kodi.do('front 10000')
reached(kodi)
for level, p in those.items():
    p.hello()
    wrong, want = [], []
    for code in range(1, 256):
        if code in (0xF0, 0xF1):
            continue
        # (how far back a film goes has a least)
        arg = 5 if code == 25 else 1 if code in P.NUMBERS else 'x' if code in P.TEXTS else ('a.b', 'x') if code in P.NAMED else (0, b'x')
        try:
            said = p.order(code, arg)
        except Refused as e:
            said = str(e)
        least = NEEDS.get(code)
        good = said == 'form' if least is None else said == 'level' if least > level else said not in ('level', 'form', 'busy')
        if not good:
            wrong.append((code, said))
        if least and least <= level and code not in (54, 65, 66, 67):
            want.append(code)
    check(not wrong, 'table: with level %d: %s' % (level, wrong))
    p.order('watch', '')
    got = [int(x.split()[1]) for x in reached(kodi)]
    check(got == want, 'table: with level %d other orders reach Kodi: %s' % (level, sorted(set(got) ^ set(want))))

# ------------------------------------------------------------------------------- what is long, and files
picture, remote = those[3], those[2]
big = os.urandom(3 * P.PIECE + 777)
left = kodi.path + '.file'
kodi.do('front 10000')
check(picture.upload(big) == 'done' and picture.order(139) == 'done', 'file: taken')
check(reached(kodi)[-1].split()[-1] == str(len(big)) and open(left, 'rb').read() == big, 'file: whole, with the order that takes it')
check(picture.order(139) == 'done' and open(left, 'rb').read() == b'', 'file: once')
picture.upload(big[:100])
check(picture.order(81, ('a.b', 'x')) == 'done' and picture.order(146, ('look', '')) == 'done' and
      open(left, 'rb').read() == big[:100], 'file: another order in between does not take it')
check(picture.order('upload', (0, b'one')) == 'done' and picture.order('upload', (4, b'x')) == 'not' and
      picture.order('upload', (3, b'two')) == 'done' and picture.order('upload', (3, b'two')) == 'not', 'file: a piece out of its place')
check(picture.order('upload', (0, b'new')) == 'done' and picture.order(139) == 'done' and open(left, 'rb').read() == b'new',
      'file: from its beginning again')
reached(kodi)
for bad in (b'\x42' + struct.pack('<i', 0), b'\x42' + struct.pack('<i', 0) + bytes(P.PIECE + 1), b'\x42' + struct.pack('<i', -1) + b'x',
            b'\x42' + struct.pack('<i', 64 << 20) + b'x', b'\x51', b'\x51\x00x', b'\x51\x05a.b', b'\x51\x03a/bx', b'\x51\x03A.Bx',
            b'\x51\x51' + b'a' * 81 + b'x', b'\x51\x03a.b\xff', b'\x51\x03a.b\n'):
    refused('form', 'file: %r' % bad[:12], lambda: picture.result(line.call(picture.seal(5, bad)), 0))
check(not reached(kodi), 'file: something that is not an order reaches Kodi')
most = bytes(2 << 20)
check(picture.upload(most) == 'done' and picture.order(139) == 'done' and os.path.getsize(left) == 2 << 20, 'file: of 2 MB')
reached(kodi)
check(picture.upload(most + b'x') == 'done' and picture.order(139) == 'not' and picture.order(139) == 'done' and
      [x.split()[-1] for x in reached(kodi)] == ['0'], 'file: longer than 2 MB, for an order that takes no more')
# (a calibration is longer, of 16 MB at most; the correction of a room, of 64; and no more than 80 of all the pages together)
most = os.urandom(64 << 20)
check(picture.upload(most) == 'done', 'file: of 64 MB')
other = Phone(line)
other.own, other.kodi = picture.own, picture.kodi
other.hello()
check(other.upload(most[:16 << 20]) == 'done' and other.order('upload', (16 << 20, b'x')) == 'busy', 'file: more than 80 MB of two pages')
check(picture.order(152, ('first', 'Room.wav')) == 'done' and open(left, 'rb').read() == most, 'file: a room of 64 MB')
check(other.order('upload', (16 << 20, b'x')) == 'done' and other.order(173, ('file', 'x')) == 'not' and
      other.order(173, ('file', 'x')) == 'done' and os.path.getsize(left) == 0, 'file: and then there is room; longer than a calibration')
check(picture.upload(most[:16 << 20]) == 'done' and picture.order(173, ('file', 'My TV.cube')) == 'done' and
      open(left, 'rb').read() == most[:16 << 20], 'file: a calibration of 16 MB')
picture.upload(most[:P.PIECE * 2047 + 1])
check(picture.order('upload', (P.PIECE * 2047 + 1, most[:P.PIECE])) == 'not', 'file: longer than 64 MB')
picture.upload(b'of the other page')
check(other.order(139) == 'done' and open(left, 'rb').read() == b'', 'file: of another page of the same phone')
picture.order(139)

long = os.urandom(300000)
open(os.path.join(work, 'data'), 'wb').write(long)
kodi.do('data ' + os.path.join(work, 'data'))
check(picture.order(80, ('system.hdr', '')) == long, 'long: what does not go in one packet')
check(picture.order('more') == 'nothing', 'long: more of what is whole')
first = picture.order(80, ('system.hdr', ''), whole=False)
n, other = picture.n - 1, picture.order(137, whole=False)
check(other == first, 'long: another one meanwhile')
# (each by the number of its order: two of them on their way at once)
both = {n: first, picture.n - 1: other}
for i in range(2):
    for of in both:
        both[of] += picture.order('moreof', of, whole=False)
check(all(long.startswith(got) and len(got) > 180000 for got in both.values()), 'long: two at once, each its own: %s' % [len(got) for got in both.values()])
for of in both:
    while len(both[of]) < len(long) and (got := picture.order('moreof', of, whole=False)) != 'nothing':
        both[of] += got
check(all(got == long for got in both.values()) and picture.order('moreof', n) == picture.order('more') == 'nothing', 'long: both, whole, and nothing is left')
check(len(first) < 65536 and those[1].order('more') == those[1].order('moreof', n) == 'nothing', 'long: of another phone')
open(os.path.join(work, 'data'), 'wb').write(bytes((4 << 20) + 1))
kodi.do('data ' + os.path.join(work, 'data'))
check(picture.order(137) == 'done', 'long: more than 4 MB is not given')
open(os.path.join(work, 'data'), 'wb').write(b'')
kodi.do('data ' + os.path.join(work, 'data'))
kodi.lines[:] = []

# ------------------------------------------------------------------------------- the analyser as it goes
def live(got):
    """What there is in an answer: what is said, and the bytes under their names"""
    size = struct.unpack('<I', got[:4])[0]
    said, at, parts = json.loads(got[4:4 + size]), 4 + size, {}
    for name, count in said['with']:
        parts[name] = got[at:at + count]
        at += count
    assert at == len(got), 'cut short'
    return said, parts


def ask(has=0, graphs=0, picture_=True, limits=False):
    return graphs | picture_ << 8 | limits << 9 | has << 10


def whole(p, answer, n):
    """An answer that was waited for apart, with all that did not go in one packet"""
    p.more = False
    all_ = p.result(answer[1], n)
    while p.more:
        all_ += p.order('moreof', n, whole=False)
    return all_


began = time.monotonic()
check(picture.order('live', ask()) == 'nothing' and .4 < time.monotonic() - began < 1.5, 'live: with no video it is not known yet, after a while')
seen = {'look': os.urandom(90000), 'cells': os.urandom(2304), 'hist': os.urandom(256), 'chart': os.urandom(2048)}
for name, data in seen.items():
    open(os.path.join(work, name), 'wb').write(data)
    kodi.do('give 216.%s data %s' % (name, os.path.join(work, name)))
open(os.path.join(work, 'said'), 'w').write('{"state":"on","n":"@G"}')
kodi.do('give 216 data ' + os.path.join(work, 'said'))
for name in ('hist', 'chart'):
    kodi.do('give 216.%s data %s' % (name, os.path.join(work, name)))
kodi.do('seen 7')
said, parts = live(picture.order('live', ask()))
check(said['g'] == said['n'] == 7 and said['state'] == 'on' and parts == {'look': seen['look']}, 'live: its picture and nothing else: %s, %s' % (said, list(parts)))
said, parts = live(picture.order('live', ask(0, 1 | 4, True, True)))
check(parts == seen, 'live: all of it, of one moment, in one answer: %s' % list(parts))
said, parts = live(picture.order('live', ask(0, 4, False)))
check(parts == {'chart': seen['chart']}, 'live: a graph without the picture: %s' % list(parts))
began = time.monotonic()
check(picture.order('live', ask(7)) == 'nothing' and .4 < time.monotonic() - began < 1.5, 'live: nothing new: it says so after a while: %.2f' % (time.monotonic() - began))
# held until there is something new, and given then
waits = line.send(1, picture.seal(5, picture.message('live', ask(7))))
time.sleep(.15)
began = time.monotonic()
kodi.do('seen 8')
got = line.take(waits)
said, parts = live(whole(picture, got, picture.n - 1))
check(got[2] - began < .1 and said['g'] == 8 and said['held'] >= 100, 'live: as soon as there is something new: %.3f, %s' % (got[2] - began, said))
# one of them at a time, and it is not of those that an order of a finger waits behind
old, n = line.send(1, picture.seal(5, picture.message('live', ask(8)))), picture.n - 1
time.sleep(.05)
kodi.do('hold')
exchanges = [line.send(1, picture.seal(5, picture.message('up'))) for i in range(4)]
time.sleep(.05)
kodi.do('free')
got = [picture.result(line.take(e)[1], picture.n - 4 + i) for i, e in enumerate(exchanges)]
check(got == ['done'] * 4, 'live: it is not one of the four that may wait: %s' % got)
new = line.send(1, picture.seal(5, picture.message('live', ask(8, 1))))
got = line.take(old, .3)
check(got and picture.result(got[1], n) == 'nothing', 'live: another one ends the one before')
began = time.monotonic()
check(picture.order('up') == 'done' and time.monotonic() - began < .1 and not line.got.get(new), 'live: an order meanwhile does not wait for it')
kodi.do('seen 9')
said, parts = live(whole(picture, line.take(new), picture.n - 2))
check(said['g'] == 9 and parts == {'hist': seen['hist'], 'look': seen['look']}, 'live: and the new one is answered: %s' % said)
# (its numbers go round: what the page has is known for one of them all the same)
kodi.do('seen %d' % ((1 << 21) + 5))
said, parts = live(picture.order('live', ask(9)))
check(said['g'] == 6 and picture.order('live', ask(6)) == 'nothing', 'live: once its numbers begin again: %s' % said)
open(os.path.join(work, 'said'), 'w').write('{"state":"none"}')
kodi.do('give 216 data ' + os.path.join(work, 'said'))
said, parts = live(picture.order('live', ask(6)))
check(said['state'] == 'none' and not parts, 'live: nothing plays: %s' % said)
kodi.do('give 216')
reached(kodi)

# ------------------------------------------------------------------------------- home automation
secret = os.urandom(32)
check(kodi.ask('key lamps123 %s pause,play,moment-2,off Lamps of the room' % secret.hex(), 'made') is not None, 'key: made')
check(kodi.ask('key other456 %s stop Other' % os.urandom(32).hex(), 'made') is not None, 'key: another one')
say = P.act('lamps123', secret, 'pause', T)
check(line.say(say) == 'done' and reached(kodi) == ['order 16 1  2 done'], 'key: a line')
again = [line.say(say), line.say(say + '\n')]
check(not reached(kodi) and again == ['again', 'again'], 'key: the same line twice')
check(line.say(P.act('lamps123', secret, 'moment-2', T)) == 'done' and line.say(P.act('lamps123', secret, 'off', T - 59)) == 'done' and
      line.say(P.act('lamps123', secret, 'play', T + 59) + '\n') == 'done' and
      reached(kodi) == ['order 177 2  3 done', 'order 104 2  2 done', 'order 16 2  2 done'], 'key: what it may')
for action in ('stop', 'moment-1', 'moment-22', 'moment-02', 'suspend', 'nothing', 'up', '16'):
    check(line.say(P.act('lamps123', secret, action, T)) == 'level', 'key: %s, which it may not' % action)
for when in (T - 61, T + 61, 0, T - 86400):
    check(line.say(P.act('lamps123', secret, 'pause', when)) == 'clock', 'key: at %d' % (when - T))
good = P.act('lamps123', secret, 'pause', T)
for what, bad in (('of another key', P.act('other456', secret, 'stop', T)), ('of no key', P.act('nobody99', secret, 'pause', T)),
                  ('with another action', good.replace(' pause ', ' off ')), ('of a later time', good.replace(str(T), str(T + 1))),
                  ('with another word', P.act('lamps123', secret, 'pause', T, 'a').replace(' a ', ' b ')),
                  ('without its mac', good.rsplit(' ', 1)[0]), ('with half its mac', good[:-32]), ('with more', good + ' x'),
                  ('with two spaces', good.replace(' pause', '  pause')), ('in capitals', good.upper()), ('empty', ''),
                  ('too long', 'a' * 5000), ('of zeros', b'\0' * 100), ('with two lines', good + '\n' + good)):
    check(line.say(bad) == 'no', 'key: a line ' + what)
check(not reached(kodi), 'key: something of that reaches Kodi')
check(line.say(good) == 'done', 'key: the line itself, after all of it')
kodi.do('time 1000')
check(line.say(P.act('lamps123', secret, 'pause', 1000)) == 'clock', 'key: with a clock that is not set')
kodi.do('time %d' % T)
kodi.do('hold')
exchange = line.send(4, P.act('lamps123', secret, 'pause', T).encode())
kodi.do('nokey lamps123')
kodi.do('free')
check(line.take(exchange) is not None, 'key: one that was taken off while its line waits')
check(line.say(P.act('lamps123', secret, 'pause', T)) == 'no', 'key: one that was taken off')
kept = kodi.ask('phones', 'phones')
check('other456' in kept and 'lamps123' not in kept and secret.hex() not in kept, 'key: what is kept of them')
reached(kodi)
for p in those.values():
    kodi.do('remove ' + p.id.hex())
rest()

# ------------------------------------------------------------------------------- the end of a permission
eva = let_in(kodi, line, 1, 'Eva')
eva.hello()
eva.listen()
eva.told()
leo = let_in(kodi, line, 2, 'Leo')
leo.hello()
kodi.do('watching %d' % (T + DAY - 100))
kodi.do('time %d' % (T + DAY + 3600))
check(eva.order('playpause') == 'done', 'end: a guest in the middle of a film')
eva.hello()
eva.listen()
check('me' in eva.told(), 'end: a guest that comes back in the middle of a film')
kodi.do('watching 0')
try:
    said = eva.order('playpause')
except Refused as e:
    said = str(e)
check(said == 'session', 'end: a guest, once the film ended: %s' % said)
refused('unknown', 'end: its hello', eva.hello)
check(leo.order('up') == 'done', 'end: one that is not a guest')
kodi.do('time %d' % (T + 91 * DAY + 3599))
check(leo.order('up') == 'done', 'end: less than 90 days after its last use')
kodi.do('time %d' % (T + 182 * DAY))
refused('unknown', 'end: more than 90 days after its last use', leo.hello)

# ------------------------------------------------------------------------------- Kodi again
sam = let_in(kodi, line, 2, 'Sam')
saves = kodi.ask('phones', 'phones').split(' ', 1)
open(os.path.join(work, 'phones'), 'w').write(saves[1].replace('|', '\n'))
check(int(saves[0]) < 80, 'file: saved %s times' % saves[0])
check(kodi.quit() == 0, 'again: it ends with an error (a sanitizer?)')
kodi = Kodi(program, 'kodi.sock', os.path.join(work, 'phones'))
kodi.do('time %d' % (T + 182 * DAY + 5))
line = Line(kodi.path)
sam.way = line
sam.hello()
check(sam.order('up') == 'done', 'kodi: a phone after Kodi starts again')
sam.listen()
sam.told()
# the porter begins again: the sessions go on
line2 = Line(kodi.path)
sam.way = line2
check(sam.order('up') == 'done', 'kodi: after the porter starts again')
# turned off while a phone listens, and on again: the new porter numbers its exchanges from the start, as the one before
sam.listen()
sam.told()
kodi.do('off')
kodi.do('on ' + os.path.join(work, 'phones'))
kodi.do('time %d' % (T + 182 * DAY + 6))
line3 = Line(kodi.path)
time.sleep(0.2)
kodi.do('tell now 1 {"s":"play"}')
time.sleep(0.3)
check(not line3.got, 'on again: a phone of before is told something, in the exchange of another one')
sam.way = line3
refused('session', 'on again: an order in a session of before', sam.order, 'up')
sam.hello()
check(sam.order('up') == 'done', 'on again: a phone that is in says hello')
sam.listen()
check(sam.told().get('now') == {'s': 'play'}, 'on again: it is told what there is')
kodi.do('off')
kodi.do('on')
kodi.do('time %d' % (T + 182 * DAY + 7))
line4 = Line(kodi.path)
sam.way = line4
refused('unknown', 'on again: a phone that is not in the file any more', sam.hello)

# ------------------------------------------------------------------------------- a key that was made on another computer
rest()
secret = os.urandom(16)
kodi.lines[:] = []
kodi.do('bykey ' + secret.hex())
refused('closed', 'key: a phone with the address', Phone(line4).meet)
refused('closed', 'key: a phone with another key', Phone(line4).meet, os.urandom(16))
lost = Phone(line4, 'Lost')
lost.meet(secret)
refused('closed', 'key: a second one while the first comes in', Phone(line4).meet, secret)
check(kodi.expect('ask', 0.3) is None, 'key: one that is on its way is asked about')
line5 = Line(kodi.path)  # (the porter begins again: whoever was on the way is not there)
mine = Phone(line5, 'Mine')
try:
    mine.meet(secret)
    mine.compare()
    ask = kodi.expect('ask').split(' ', 3)
    check(ask[2:] == ['code', 'Mine'], 'key: asked %s' % ask)
    kodi.do('answer %s key' % ask[0])
    check(mine.wait_in() == 0, 'key: its permission: %s' % mine.state)
    refused('closed', 'key: the same key again', Phone(line5).meet, secret)
    mine.hello()
    check(mine.order('up') == 'level' and mine.order('playpause') == 'level', 'key: what it may')
except Refused as e:
    check(False, 'key: a phone that is lost on the way spends the key: %s' % e)
check(kodi.quit() == 0, 'key: it ends with an error (a sanitizer?)')

# ------------------------------------------------------------------------------- as many phones as there may be
now = T + 182 * DAY + 9
saved = saves[1].replace('|', '\n').rstrip('\n').split('\n')
others = 16 - sum(x.startswith('phone ') for x in saved)
at = next(i for i, x in enumerate(saved) if x.startswith('phone '))
saved[at:at] = ['phone %s 2 %d %d Other %d' % (P.raw(P.X25519PrivateKey.generate().public_key()).hex(), now, now, n)
                for n in range(others)]
open(os.path.join(work, 'phones'), 'w').write('\n'.join(saved) + '\n')
kodi = Kodi(program, 'kodi.sock', os.path.join(work, 'phones'))
kodi.do('time %d' % now)
line = Line(kodi.path)
secret = kodi.window()
refused('full', 'full: one more phone', Phone(line).meet, secret)
check(kodi.expect('full') is not None, 'full: the TV is told why')
check(kodi.expect('ask', 0.3) is None, 'full: nobody is asked about it')
refused('closed', 'full: the window stays open', Phone(line).meet, secret)
kodi.window()
refused('full', 'full: one more phone that wrote the address', Phone(line).meet)
sam.way = line
try:
    let_in(kodi, line, 3, 'Sam', phone=sam)
    sam.hello()
    check(sam.order('up') == 'done', 'full: one that is in already may ask again')
except Refused as e:
    check(False, 'full: one that is in already may ask again: refused as "%s"' % e)
kodi.do('remove ' + sam.id.hex())
let_in(kodi, line, 2, 'Una')  # (in the place that is left)
check(kodi.quit() == 0, 'kodi: it ends with an error (a sanitizer?)')
check(not os.path.exists(kodi.path), 'kodi: the socket is left')
print(('PASSED' if not failed else 'FAILED') + ': %d failed of %d checks' % (failed, checks))
sys.exit(failed != 0)
