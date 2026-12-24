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
from bench import CODES, Checks, Program, Screen
from fake_meters import METERS, Faulty, I1d3, Meter, Spyder5, config

path = sys.argv[1]
many = int(sys.argv[2]) if len(sys.argv) > 2 else 300
check = Checks()
WORDS = 'none busy wrong codes locked gone silent black light position bright misread impossible unsupported file internal'.split()
READ = {'i1d3': (0x01, 0x02), 'i1d3-b': (0x04,), 'spyder3': (0xc1,), 'spyder4': (0xc1,), 'spyder5': (0xc1,), 'spyderx': (0xd2,), 'spyderx2': (0xf2,), 'spyder2024': (0xfa,),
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
    for name in ('spyder3', 'spyder4', 'spyder5'):  # (it is asked again, five times, for what is not of the size that it has)
        pool.submit(named, name, 'stall', 'silent')
        pool.submit(named, name, 'short', 'silent')
        pool.submit(named, name, 'garbage', 'wrong', reading=False)
    # numbers that are none
    pool.submit(named, 'spyder2024', 'nan', 'impossible')
    pool.submit(named, 'spyder2024', 'big', 'impossible')


def opened(meter, screen=None):
    p = Program(path, meter)
    answer = p.ask('open')
    return answer, p.close()


check('no meter', opened(None) == ('error none', (0, '')))
meter, _ = make('i1d3')
meter.busy = 1
check('one that another program has', opened(meter) == ('error busy', (0, '')))
meter, _ = make('spyder5')
meter.busy = 5
check('a Spyder 5 whose program is still ending what it read: is waited for', opened(meter)[0].startswith('ok '))
meter.busy = 10 ** 9
check('... and not for ever', opened(meter) == ('error busy', (0, '')))

# ---- one that asks for a code
def asks(codes, key=5, kind=1):
    """what is answered to the codes, and then to open; how many of them were tried, and what was answered to the meter"""
    meter = METERS['i1d3'](Screen(physics.Display()), key=key, kind=kind)
    p = Program(path, meter)
    first = p.codes(codes) if codes is not None else None
    return first, p.ask('open'), meter.tries, p.close()


check('one that asks for a code, and there are none', asks(None) == (None, 'error codes', 0, (0, '')), asks(None))
check('one that no code opens', asks(CODES, -1) == ('ok', 'error locked', 6, (0, '')), asks(CODES, -1))
check('one that does not ask is opened with codes too', asks(CODES, 0)[1:3] == (asks(None, 0)[1], 0), asks(CODES, 0))
for line, said in {'disppro nec_ssp': 'model=i1d3 black=no ambient=1 lights=1 version=v1.03 name=NEC SpectraSensor Pro',
                   'munkdisp unk': 'model=colormunki black=no ambient=1 lights=1 version=v1.03 name=ColorMunki Display'}.items():
    one = asks(line.encode() + b' 00000001 ffffffff\n', 1, 2 if 'munk' in line else 1)
    check('what opens with a code of "%s" is that' % line, one[1] == 'ok ' + said, one)
answers = []
for codes in (CODES, CODES.replace(b'10101010', b'10101011')):
    meter = METERS['i1d3'](Screen(physics.Display()), key=1)
    p = Program(path, meter)
    p.codes(codes), p.ask('open'), p.close()
    answers.append(meter.answers[0])
check('what is answered to it is of the code', answers[0] != answers[1])
ONE = b'disppro unk 01020304 05060708\n'
for what, codes in {
        'nothing but an end': b'\n', 'without its end': ONE[:-1], 'without a half': b'disppro unk 01020304\n',
        'with more than a line has': b'disppro unk 01020304 05060708 \n', 'a half of nothing': b'disppro unk 00000000 05060708\n',
        'a short half': b'disppro unk 1020304 05060708\n', 'a long half': b'disppro unk 010203040 05060708\n',
        'in capitals': b'disppro unk 0102030A 05060708\n', 'with a sign': b'disppro unk -1020304 05060708\n',
        'of a kind that there is not': b'other unk 01020304 05060708\n', 'of a kind that is only a maker': b'nec_ssp unk 01020304 05060708\n',
        'a maker that there is not': b'disppro other 01020304 05060708\n', 'a long word': b'd' * 200 + b' unk 01020304 05060708\n',
        'two spaces': b'disppro  unk 01020304 05060708\n', 'too many': ONE * 21, 'one that is not after others': ONE * 3 + b'x',
        'with a zero in it': ONE + b'\0' + ONE, 'the row of the driver': b'{ "i1Display3 ", { 0x1, 0x2 }, i1d3_disppro, i1d3_unk },\n',
        'as a file of Windows': ONE[:-1] + b'\r\n'}.items():
    answer = asks(codes)
    check('no codes, %s: refused' % what, answer == ('error codes', 'error codes', 0, (0, '')), answer)
check('as many as there is room for', asks(ONE * 20, 20)[1].startswith('ok ') and asks(ONE * 20, -1)[2] == 20)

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


# ---- a Spyder 3, 4 or 5 whose memory is wrong
def spyder(what, change, sign=True, word='wrong', names=('spyder4', 'spyder5')):
    for name in names:
        meter, _ = make(name)
        change(meter)
        if sign:
            meter.sign(meter.memory)
        got = opened(meter)
        check('a %s whose memory has %s: %s' % (name, what, word or 'is good'),
              (got[0] == 'error ' + word if word else got[0].startswith('ok')) and got[1] == (0, ''), got)


def seven(meter, value):
    struct.pack_into(meter.order + '287H', meter.memory, meter.where, *([value] * 287))


def straight(meter, *values):
    struct.pack_into('>%df' % len(values), meter.memory, 60, *values)


def any_of_it(meter):
    r = random.Random(7)
    meter.memory[21:1020] = bytes(r.randrange(256) for _ in range(999))


ALL_OF_THEM = ('spyder3', 'spyder4', 'spyder5')
spyder('the version of a Spyder 3', lambda m: m.memory.__setitem__(5, 4))
spyder('the version of a Spyder 4', lambda m: m.memory.__setitem__(5, 7), names=('spyder3',))
spyder('a version that nobody has tried', lambda m: m.memory.__setitem__(5, 5), names=ALL_OF_THEM)
spyder('a version that there is not', lambda m: m.memory.__setitem__(5, 11), names=ALL_OF_THEM)
spyder('a sum that is wrong', lambda m: m.memory.__setitem__(700, m.memory[700] ^ 1), sign=False)
spyder('nothing of its sensors (zeros)', lambda m: seven(m, 0))
spyder('the same of its seven sensors', lambda m: seven(m, 65535))
spyder('a scale of nothing', lambda m: m.memory.__setitem__(slice(21, 23), b'\0\0'))
spyder('a scale a hundred times smaller', lambda m: struct.pack_into('>H', m.memory, 21, 10), word=None)  # (it is its own)
spyder('a number that is none', lambda m: straight(m, float('nan')))
spyder('nothing of what is not straight', lambda m: straight(m, *([0.0] * 27)))
spyder('X, Y and Z ten times as much as they are', lambda m: straight(m, 10.0, 0.0, 0.0))
spyder('anything', any_of_it)
spyder('what a real one may be bent', lambda m: straight(m, 1.0, 0, 0, 1e-5, 0, 0, 1e-4, 0, 0, 0, 1.01), word=None)


def spyder3(what, change, word='wrong'):
    spyder(what, change, word=word, names=('spyder3',))


def at(place, *values):
    return lambda m: struct.pack_into('>%df' % len(values), m.memory, place, *values)


def rest(meter):
    r = random.Random(9)
    meter.memory[16:256] = bytes(r.randrange(256) for _ in range(240))


spyder3('nothing (zeros)', lambda m: m.memory.__setitem__(slice(16, 512), bytes(496)))
spyder3('nothing (ones)', lambda m: m.memory.__setitem__(slice(16, 512), b'\xff' * 496))
spyder3('nothing for Z', at(328, *([0.0] * 9)))
spyder3('less than nothing for X', at(256, *([-0.1] * 9)))
spyder3('a number that is none', at(300, float('nan')))
spyder3('one that is infinite', at(420, float('inf')))
spyder3('light where there is none', at(292, 500.0))
spyder3('nothing of what is not straight', at(384, *([0.0] * 27)))
spyder3('X ten times as much as it is', at(384, 10.0))
spyder3('squares larger than what they are of', at(384 + 24, 0.1))
spyder3('anything', lambda m: m.memory.__setitem__(slice(256, 512), random.Random(8).randbytes(256)))
spyder3('what a real one may be bent', at(384, 1.0, 0, 0, 1e-5, 0, 0, 1e-4, 0, 0, 0, 1.01), word=None)
spyder3('anything in what it is not read with', rest, word=None)

# ---- light that it cannot read
for name in ('i1d3', 'i1d3-b', 'spyder3', 'spyder4', 'spyder5', 'colorhug2'):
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
    'more codes than there may be': [b'codes 1025\n'],
    'codes of no size': [b'codes 0\n'],
    'codes of a size that is no number': [b'codes 1x\n'],
    'codes again': [b'codes 30\n' + ONE, b'codes 30\n'],
    'codes once it is open': [b'open\n', b'codes 30\n'],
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
for name in ('spyder3', 'spyder4', 'spyder5'):
    meter, screen = make(name)
    screen.display.rgb = (0.0, 0.0, 0.0)  # it reads for the longest
    p = Program(path, meter)
    p.ask('open')
    p.say('read')
    time.sleep(0.08)
    before = len(p.usb.waiting)
    code, text = p.close()
    check('%s: ends what it reads when the player goes away, and leaves nothing for who comes next' % name,
          code == 0 and text == '' and before > 0 and p.usb.waiting == [] and not meter.wrong,
          (code, text, before, len(p.usb.waiting), meter.wrong))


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
    if r.random() < 0.5 and isinstance(meter, Spyder5):
        for _ in range(r.randrange(1, 60)):
            meter.memory[r.randrange(6, len(meter.memory) - 4)] = r.randrange(256)
        meter.sign(meter.memory)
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
