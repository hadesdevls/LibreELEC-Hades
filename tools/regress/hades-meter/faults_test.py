# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# hades-meter with meters that are broken, that go away, or that are not meters; and with a player that says what it
# should not. It says what happened by its name, never a number that cannot be, and never fails by itself.
# Usage: faults_test.py HADES-METER [HOW-MANY-AT-RANDOM]
import random
import struct
import sys
import time
from concurrent.futures import ThreadPoolExecutor

import physics
from bench import Checks, Program, Screen
from fake_meters import METERS, Faulty, I1d3, Meter, config

path = sys.argv[1]
many = int(sys.argv[2]) if len(sys.argv) > 2 else 300
check = Checks()
WORDS = 'none busy wrong locked gone silent black light position bright misread impossible unsupported file internal'.split()
READ = {'i1d3': (0x01, 0x02), 'i1d3-b': (0x04,), 'spyderx': (0xd2,), 'spyderx2': (0xf2,), 'spyder2024': (0xfa,),
        'colorhug': (0x23,), 'colorhug2': (0x23,)}


def make(name, screen=None, **more):
    screen = screen or Screen(physics.Display('oled', peak=100.0))
    return METERS[name](screen, **more), screen


def session(meter, screen, then=('read',), speed=0.0):
    """opens it, takes its black if it needs to, and says the rest: the answers, how it ended"""
    p = Program(path, meter, speed)
    out = [p.ask('open')]
    if 'black=must' in out[0]:
        screen.covered = True
        out.append(p.ask('black'))
        screen.covered = False
    if out[-1].startswith('ok'):
        out += [p.ask(line) for line in then]
    return out, p.close()


def well(result):
    """whether it went as it should whatever happened: words that there are, numbers that can be, no fault of its own"""
    out, (code, text) = result
    if code != 0 or text:
        return False
    for line in out:
        words = line.split()
        if not words or words[0] not in ('ok', 'xyz', 'lux', 'error') or (words[0] == 'error' and words[1] not in WORDS):
            return words == [] and out[0].startswith('error')
        if words[0] == 'xyz' and not all(-5.0 <= float(v) <= 100000.0 for v in words[1:4]):
            return False
    return True


# ---- what happens, by its name
def named(name, what, word, at=0, then=('read',), reading=True, **more):
    meter, screen = make(name)
    result = session(Faulty(meter, what, at, only=READ[name] if reading else None, **more), screen, then)
    check('%s, %s when %s: %s' % (name, what, 'it reads' if reading else 'it is opened (%d)' % at, word),
          well(result) and result[0][-1] == 'error ' + word, result)


with ThreadPoolExecutor(12) as pool:
    for name in READ:
        pool.submit(named, name, 'silent', 'silent')
        pool.submit(named, name, 'gone', 'gone')
        pool.submit(named, name, 'silent', 'silent', reading=False)
        pool.submit(named, name, 'gone', 'gone', reading=False, at=1)
        pool.submit(named, name, 'late', 'silent')
    for name in ('i1d3', 'i1d3-b', 'colorhug', 'colorhug2'):
        pool.submit(named, name, 'echo', 'wrong')
        pool.submit(named, name, 'error', 'wrong')
    for name in ('i1d3', 'spyderx', 'spyderx2', 'colorhug2'):
        pool.submit(named, name, 'garbage', 'silent' if name.startswith('spyder') else 'wrong', reading=False)
    # numbers that are none
    pool.submit(named, 'spyder2024', 'nan', 'impossible')
    pool.submit(named, 'spyder2024', 'big', 'impossible')


def opened(meter, screen=None):
    p = Program(path, meter)
    answer = p.ask('open')
    return answer, p.close()


check('no meter', opened(None) == ('error none', (0, '')))
meter, _ = make('i1d3')
meter.busy = True
check('one that another program has', opened(meter) == ('error busy', (0, '')))
check('one that no key opens', opened(METERS['i1d3'](Screen(physics.Display()), key=-1))[0] == 'error locked')

# ---- a device that says that it is a meter
_, screen = make('i1d3')
END = ((0x81, 3, 64, 1), (0x01, 3, 64, 1))
GOOD = config([(0, (3, 0, 0, b'', END))])


class Impostor(Meter):
    vendor, product = 0x0765, 0x5020
    bytes_of = GOOD

    def config(self):
        return self.bytes_of

    def out(self, data):
        return 0.0, b'\0' * 64


IMPOSTORS = {
    'a keyboard': config([(0, (3, 1, 1, b'', ((0x81, 3, 8, 10),)))]),
    'a disk': config([(0, (8, 6, 0x50, b'', ((0x82, 2, 512, 0), (0x02, 2, 512, 0))))]),
    'a camera (isochronous)': config([(0, (14, 2, 0, b'', ((0x81, 1, 1023, 1), (0x01, 1, 1023, 1))))]),
    'packets of nothing': config([(0, (3, 0, 0, b'', ((0x81, 3, 0, 1), (0x01, 3, 64, 1))))]),
    'both endpoints, each in another interface': config([(0, (3, 0, 0, b'', END[:1])), (1, (3, 0, 0, b'', END[1:]))]),
    'no configuration': b'',
    'a descriptor of no size': GOOD[:9] + b'\0\0' + GOOD[11:],
    'a descriptor that goes past the end': GOOD[:-7] + b'\xff' + GOOD[-6:],
    'half of them': GOOD[:20],
}
for what, body in IMPOSTORS.items():
    meter = Impostor(screen)
    meter.bytes_of = body
    got = opened(meter)
    check('says that it is an i1Display, and is %s: is not talked to' % what, got == ('error wrong', (0, '')) and True, got)
got = opened(Impostor(screen))
check('says that it is an i1Display, and answers zeros', got[0].startswith('error ') and got[1] == (0, ''), got)
short = Impostor(screen)
short.device = lambda: b'\x12\x01'
check('says nothing of itself', opened(short) == ('error wrong', (0, '')))


# ---- an i1Display whose memory is wrong
def memory(what, change, sign=True, word='wrong'):
    meter = I1d3(screen, aio=True, revision=b'A-02')
    change(meter)
    if sign:
        meter.sign(meter.external)
    got = opened(meter)
    check('an i1Display whose memory has %s: %s' % (what, word or 'is good'),
          (got[0] == 'error ' + word if word else got[0].startswith('ok')) and got[1] == (0, ''), got)


def floats(meter, value, first=0, count=351 * 3):
    struct.pack_into('<%df' % count, meter.external, 0x26 + 4 * first, *([value] * count))


def scale(meter, channel, factor):
    v = struct.unpack_from('<351f', meter.external, 0x26 + channel * 351 * 4)
    struct.pack_into('<351f', meter.external, 0x26 + channel * 351 * 4, *(x * factor for x in v))


def shuffle(meter):
    r = random.Random(3)
    meter.external[0x26:0x26 + 351 * 12] = bytes(r.randrange(256) for _ in range(351 * 12))


memory('one value that is not a number', lambda m: floats(m, float('nan'), 700, 1))
memory('one that is infinite', lambda m: floats(m, float('inf'), 40, 1))
memory('nothing (zeros)', lambda m: floats(m, 0.0))
memory('nothing (ones)', lambda m: m.external.__setitem__(slice(0x26, 0x26 + 351 * 12), b'\xff' * (351 * 12)))
memory('the same for its three sensors', lambda m: m.external.__setitem__(
    slice(0x26 + 1404, 0x26 + 4212), bytes(m.external[0x26:0x26 + 1404]) * 2))
memory('anything', shuffle)
memory('a sensor that sees less than nothing', lambda m: scale(m, 1, -1.0))
memory('a sensor with half the others\' scale', lambda m: scale(m, 1, 0.5), word=None)  # (as they may: it is its own scale)
memory('a sum that is wrong, and nothing else', lambda m: m.external.__setitem__(2, m.external[2] ^ 1), sign=False, word=None)

# ---- light that it cannot read
for name in ('i1d3', 'i1d3-b', 'colorhug2'):
    meter, screen = make(name, Screen(physics.Display('oled', peak=60000.0)))
    result = session(meter, screen)
    check('%s: more light than it can read' % name, well(result) and result[0][-1] in ('error bright', 'error impossible'), result)

# ---- in the dark it takes long, and says so in time
meter, screen = make('i1d3', Screen(physics.Display('oled', peak=100.0)))
screen.display.rgb = (0.0, 0.0, 0.0)
start = time.monotonic()
result = session(meter, screen, speed=0.05)
check('i1d3: reads a black screen', well(result) and result[0][-1].startswith('xyz ') and
      abs(float(result[0][-1].split()[2])) < 0.002, result)
check('i1d3: which takes it seconds', time.monotonic() - start > 0.2, time.monotonic() - start)

# ---- it is unplugged, and is back: another run finds it
meter, screen = make('i1d3-b')
result = session(Faulty(meter, 'gone', at=1, only=READ['i1d3-b']), screen, ('read', 'read', 'read'))
answers = result[0]
check('it reads once, is unplugged, and says so for ever', well(result) and answers[1].startswith('xyz ') and
      answers[2] == answers[3] == 'error gone', result)
result = session(meter, screen)
check('and plugged in again, reads', well(result) and result[0][-1].startswith('xyz '), result)
# one that does not answer once, for a moment
meter, screen = make('i1d3-b')
result = session(Faulty(meter, 'silent', at=0, once=True, only=READ['i1d3-b']), screen, ('read', 'read'))
check('it misses one answer, and gives the next', well(result) and result[0][1] == 'error silent' and
      result[0][2].startswith('xyz '), result)
# a ColorHug with no matrix for a kind of display
meter, screen = make('colorhug2')
p = Program(path, meter)
p.ask('open')
kinds, _ = p.types()
crt = [k[0] for k in kinds if k[1] == 'lamp'][0]
answers = p.ask('type ' + crt), p.ask('read'), p.ask('type 0'), p.ask('read')
check('a ColorHug2 without a matrix for projectors says so, and goes on',
      answers[:3] == ('ok', 'error unsupported', 'ok') and answers[3].startswith('xyz '), answers)
p.close()

# ---- the player
for what, lines in {
    'something before "open"': [b'read\n'],
    'an order that there is not': [b'open\n', b'erase\n'],
    'a line without an end': [b'open\n', b'r' * 5000],
    'bytes that are no text': [b'open\n', b'\x00\xff\x80read\n'],
    'an empty line': [b'open\n', b'\n'],
    'to open twice': [b'open\n', b'open\n'],
    'a file larger than there may be': [b'open\n', b'correction 1048577\n'],
    'a file of less than nothing': [b'open\n', b'correction -1\n'],
    'a file without a size': [b'open\n', b'correction \n'],
}.items():
    meter, screen = make('i1d3-b')
    p = Program(path, meter)
    last = ''
    for line in lines:
        try:
            p.end.sendall(line)
        except OSError:
            break
        last = p.hear()
    code, text = p.close()
    check('the player says %s: it ends' % what, last == '' and code == 1 and text == '', (last, code, text))
meter, screen = make('i1d3-b')
p = Program(path, meter)
p.ask('open')
check('the player asks for a kind of display that there is not',
      [p.ask('type ' + t) for t in ('99', '-1', 'x', '', '1x', '99999999999999999999')] == ['error unsupported'] * 6)
p.close()

# ---- it goes away while the meter is reading
for name in ('i1d3-b', 'spyderx2', 'colorhug2'):
    meter, screen = make(name)
    p = Program(path, Faulty(meter, 'late', only=READ[name]), speed=1.0)
    p.ask('open')
    p.say('read')
    time.sleep(0.3)
    start = time.monotonic()
    code, text = p.close()
    check('%s: ends when the player goes away while it reads' % name,
          code == 0 and text == '' and time.monotonic() - start < 1.5, (code, text, time.monotonic() - start))


# ---- anything at all
def at_random(seed):
    r = random.Random(seed)
    name = r.choice(sorted(METERS))
    meter, screen = make(name, seed=seed)
    what = r.choice(('flip', 'flip', 'flip', 'garbage', 'short', 'long', 'nan', 'big', 'error', 'echo', 'stall', 'silent'))
    if r.random() < 0.4 and isinstance(meter, I1d3):  # its memory
        for _ in range(r.randrange(1, 400)):
            meter.external[r.randrange(8192)] = r.randrange(256)
        meter.sign(meter.external)
    faulty = Faulty(meter, what, at=r.choice((0, 1, 2, 5, 9, 15, 40, 160, 170, 180)), seed=seed, once=r.random() < 0.5)
    then = [r.choice(('read', 'read', 'ambient', 'black', 'type %d' % r.randrange(9))) for _ in range(6)]
    result = session(faulty, screen, then)
    return well(result), (seed, name, what, result)


with ThreadPoolExecutor(12) as pool:
    results = list(pool.map(at_random, range(many)))
bad = [r[1] for r in results if not r[0]]
got = [r[1][3][0] for r in results]
check('%d broken meters at random: none makes it fail' % many, not bad, bad[:2])
check('and some of them were opened, and read', sum(g[0].startswith('ok') for g in got) > many // 10 and
      sum(any(a.startswith('xyz') for a in g) for g in got) > many // 20)
print('  (opened %d, with a reading %d)' % (sum(g[0].startswith('ok') for g in got), sum(any(a.startswith('xyz') for a in g) for g in got)))
check.end()
