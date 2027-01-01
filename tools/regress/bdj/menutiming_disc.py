# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# menutiming_disc.py <folder>: small discs with a menu in the clip of its playlist, for menutiming_test.c.
# Each is a BDMV folder made here byte by byte: a movie object that plays playlist 0, one clip of filler and the
# interactive graphics (IG) of the menu, each page at the place and with the time that the disc says; or playlists
# with a menu of its own for each play item, in the film or in a clip of a sub-path.
import struct
import sys
from pathlib import Path

UNIT = 6144
START = 600 * 90000   # the time of the first picture of the clips, 90 kHz
IG_PID = 0x1400

def be(n, v):
    return v.to_bytes(n, 'big')

# movie object commands: group and sub-group, option of the branch or the set, operands (a number or a register)
def cmd(count, group, sub, branch=0, setting=0, dst=0, src=0):
    imm = (0x80 if count > 0 else 0) | (0x40 if count > 1 else 0)
    return bytes([count << 5 | group << 3 | sub, imm | branch, 0, setting]) + be(4, dst) + be(4, src)

def play_playlist(n):
    return cmd(1, 0, 2, branch=0, dst=n)

def play_from_item(n, item):
    return cmd(2, 0, 2, branch=1, dst=n, src=item)

def choose_menu(n):
    return cmd(2, 2, 1, setting=1, src=0x80000000 | n << 16)

def link_item(n):
    return cmd(1, 0, 2, branch=4, dst=n)

def jump_object(n):
    return cmd(1, 0, 1, branch=0, dst=n)

def button(number, x, commands, left=None, right=None, auto=False):
    out = be(2, number) + be(2, 0xffff) + bytes([0x80 if auto else 0]) + be(2, x) + be(2, 100)
    out += be(2, number) + be(2, number) + be(2, left or number) + be(2, right or number)
    # its pictures: object 1, 2 when it is selected and 1 when it is pressed, one after the other of each
    out += be(2, 1) + be(2, 1) + b'\0' + b'\xff' + be(2, 2) + be(2, 2) + b'\0' + b'\xff' + be(2, 1) + be(2, 1)
    return out + be(2, len(commands)) + b''.join(commands)

def composition(buttons, selected):
    page = bytes([0, 0]) + bytes(8) + bytes([0, 0]) + bytes([0, 0]) + b'\0' + be(2, selected) + be(2, 0xffff)
    page += b'\0' + bytes([len(buttons)])
    for number, data in buttons:
        page += be(2, number) + b'\x01' + data
    data = b'\x80' + be(3, 0) + b'\x01' + page     # the sub-path model has no time-outs; menu always on
    return be(3, len(data)) + data

VIDEO = be(2, 1920) + be(2, 1080) + b'\x10'

# the segments of a display set; pieces: in how many the composition comes
def display_set(buttons, selected, number, pieces=1):
    data = composition(buttons, selected)
    head = VIDEO + be(2, number) + b'\x80'
    out = []
    step = (len(data) + pieces - 1) // pieces
    for i in range(pieces):
        flags = (0x80 if i == 0 else 0) | (0x40 if i == pieces - 1 else 0)
        out.append((0x18, head + bytes([flags]) + data[i * step:(i + 1) * step]))
    palette = bytes([0, 0]) + bytes([1, 235, 128, 128, 255])
    # an object of 8x8: each line is a run of 8 of the colour 1, and its end
    rle = (bytes([0, 0x88, 1]) + bytes([0, 0])) * 8
    out.append((0x14, palette))
    for n in (1, 2):
        out.append((0x15, be(2, n) + b'\0' + b'\xc0' + be(3, len(rle) + 4) + be(2, 8) + be(2, 8) + rle))
    out.append((0x80, b''))
    return out

def pes(segment, pts):
    kind, data = segment
    body = bytes([kind]) + be(2, len(data)) + data
    stamp = bytes([0x21 | (pts >> 29) & 0xe]) + be(2, (pts >> 14) & 0xfffe | 1) + be(2, (pts << 1) & 0xfffe | 1)
    return b'\0\0\1\xbd' + be(2, len(body) + 8) + b'\x84\x80\x05' + stamp + body

class Clip:
    def __init__(self, units):
        self.packets = [None] * (units * 32)
        self.counter = {}

    # the segments from a unit on, one packet of every 'every'; returns the unit after the last packet
    def put(self, unit, segments, pts, every=2, pid=IG_PID):
        at = unit * 32
        for segment in segments:
            # (what is not the composition has a time before its page's: when it is decoded)
            data = pes(segment, pts if segment[0] == 0x18 else pts - 45000)
            first = True
            while data:
                part = data[:184]
                data = data[184:]
                control = 0x10
                if len(part) < 184:
                    room = 184 - len(part)
                    part = bytes([room - 1]) + (b'\0' + b'\xff' * (room - 2) if room > 1 else b'') + part
                    control = 0x30
                while self.packets[at] is not None:
                    at += 1
                self.packets[at] = b'\0' * 4 + b'\x47' + be(2, pid | (0x4000 if first else 0)) + \
                    bytes([control | self.counter.get(pid, 0)]) + part
                self.counter[pid] = (self.counter.get(pid, 0) + 1) & 15
                first = False
                at += every
        return (at + 31) // 32

    def data(self):
        # (0x1011, the video: nothing that is decoded here)
        filler = b'\0' * 4 + b'\x47' + be(2, 0x1011) + b'\x10' + b'\xff' * 184
        return b''.join(p or filler for p in self.packets)

# a menu of a play item: the PID of its IG stream, in the film; or with the number of the sub-path that has it
def menu_stream(pid, path=None):
    where = bytes([9, 1]) + be(2, pid) + bytes(6) if path is None else bytes([9, 2, path, 0]) + be(2, pid) + bytes(4)
    return where + bytes([5, 0x91]) + b'eng' + b'\0'

# items: the clip, the seconds of it and its menus; subs: the plays of each sub-path (of type 3, the one of a menu that
# is read ahead): the clip, where it begins and ends in it, in seconds, and the play item that it goes with
def playlist(items, subs=()):
    out = b''
    for clip, seconds, *menus in items:
        menus = menus[0] if menus else [(IG_PID,)]
        video = bytes([9, 1]) + be(2, 0x1011) + bytes(6) + bytes([5, 0x1b, 0x61]) + bytes(3)
        stn = bytes(2) + bytes([1, 0, 0, len(menus), 0, 0, 0, 0]) + bytes(4) + video + \
            b''.join(menu_stream(*m) for m in menus)
        item = b'%05dM2TS' % clip + be(2, 1) + b'\0' + be(4, START // 2) + be(4, START // 2 + seconds * 45000)
        item += bytes(8) + b'\0' + b'\0' + bytes(2) + be(2, len(stn)) + stn
        out += be(2, len(item)) + item
    for plays in subs:
        path = b''
        for clip, begin, end, sync in plays:
            play = b'%05dM2TS' % clip + be(4, 2) + b'\0' + be(4, START // 2 + begin * 45000) + \
                be(4, START // 2 + end * 45000) + be(2, sync) + be(4, START // 2)
            path += be(2, len(play)) + play
        path = b'\0' + b'\3' + be(2, 0) + b'\0' + bytes([len(plays)]) + path
        out += be(4, len(path)) + path
    body = bytes(2) + be(2, len(items)) + be(2, len(subs)) + out
    info = b'\0' + b'\1' + bytes(2) + bytes(8) + bytes(2)
    head_len = 40 + 4 + len(info)
    lists = be(4, len(body)) + body
    marks = be(4, 2) + be(2, 0)
    return b'MPLS0200' + be(4, head_len) + be(4, head_len + len(lists)) + be(4, 0) + bytes(20) + \
        be(4, len(info)) + info + lists + marks

# pictures: the seconds where the clip can be entered (ten units each)
def clipinfo(packets, seconds, pictures=()):
    clip = bytes(2) + bytes([1, 1]) + be(4, 0) + be(4, 6000000) + be(4, packets) + bytes(128) + be(2, 0)
    clip = be(4, len(clip)) + clip
    sequence = b'\0' + b'\1' + be(4, 0) + bytes([1, 0]) + be(2, 0x1001) + be(4, 0) + be(4, START // 2) + \
        be(4, START // 2 + seconds * 45000)
    sequence = be(4, len(sequence)) + sequence
    streams = be(2, 0x1011) + bytes([21, 0x1b, 0x61, 0x30]) + bytes(18) + be(2, IG_PID) + bytes([21, 0x91]) + \
        b'eng' + bytes(17)
    program = b'\0' + b'\1' + be(4, 0) + be(2, 0x100) + bytes([2, 0]) + streams
    program = be(4, len(program)) + program
    cpi = be(4, 0)
    if pictures:
        coarse, fine = b'', b''
        for n, s in enumerate(pictures):
            at, packet = START // 2 + s * 45000, s * 320
            coarse += be(8, n << 46 | (at >> 18 & 0x3fff) << 32 | packet)
            fine += be(4, 1 << 28 | (at >> 8 & 0x7ff) << 17 | packet & 0x1ffff)
        table = be(4, 4 + len(coarse)) + coarse + fine
        entry = 0x1011 << 80 | 1 << 66 | len(pictures) << 50 | len(pictures) << 32 | 14
        cpi = be(2, 1) + b'\0\1' + be(12, entry) + table
        cpi = be(4, len(cpi)) + cpi
    a = 40 + len(clip)
    b = a + len(sequence)
    c = b + len(program)
    return b'HDMV0200' + be(4, a) + be(4, b) + be(4, c) + be(4, c + len(cpi)) + be(4, 0) + bytes(12) + clip + sequence + \
        program + cpi + be(4, 0)

def disc(folder, objects, playlists, clips):
    root = Path(folder) / 'BDMV'
    for name in ('PLAYLIST', 'CLIPINF', 'STREAM'):
        (root / name).mkdir(parents=True)
    def item(n):
        return be(4, 0x40000000) + be(2, 0x4000) + be(2, n) + be(4, 0)
    index = item(0) + item(0) + be(2, 1) + item(0)
    app = be(4, 34) + bytes(34)
    (root / 'index.bdmv').write_bytes(b'INDX0200' + be(4, 78) + be(4, 0) + bytes(24) + app + be(4, len(index)) + index)
    body = bytes(4) + be(2, len(objects))
    for commands in objects:
        body += be(2, 0) + be(2, len(commands)) + b''.join(commands)
    (root / 'MovieObject.bdmv').write_bytes(b'MOBJ0200' + be(4, 0) + bytes(28) + be(4, len(body)) + body)
    for n, items in enumerate(playlists):
        (root / 'PLAYLIST' / ('%05d.mpls' % n)).write_bytes(playlist(*items) if isinstance(items, tuple) else playlist(items))
    for n, (clip, seconds, *pictures) in enumerate(clips):
        data = clip.data()
        (root / 'STREAM' / ('%05d.m2ts' % n)).write_bytes(data)
        (root / 'CLIPINF' / ('%05d.clpi' % n)).write_bytes(clipinfo(len(data) // 192, seconds, *pictures))

def seconds(s):
    return START + int(s * 90000)

# two buttons, their page known by where the first is
def page(x, number=0, pieces=1, first=(), second=(), selected=1):
    return display_set([(1, button(1, x, first or [jump_object(1)], right=2)),
                        (2, button(2, x + 200, second or [jump_object(1)], left=1))], selected, number, pieces)

def make(out):
    out = Path(out)
    # one second of the clips is ten units

    # pages: three pages in a clip of 20 s, read at 0, 5 and 12 s, for the pictures of 2, 9 and 13 s; the
    # second in three pieces, and with its segments far from each other
    clip = Clip(200)
    clip.put(0, page(100), seconds(2))
    clip.put(50, page(500, 1, pieces=3), seconds(9), every=20)
    clip.put(120, page(900, 2), seconds(13))
    disc(out / 'pages', [[play_playlist(0), jump_object(0)], [play_playlist(1), jump_object(1)]],
         [[(0, 20)], [(1, 5)]], [(clip, 20), (Clip(50), 5)])

    # loop: a menu whose playlist is repeated, with its page at its beginning
    clip = Clip(60)
    clip.put(0, page(100), seconds(0))
    disc(out / 'loop', [[play_playlist(0), jump_object(0)], [play_playlist(1), jump_object(1)]],
         [[(0, 6)], [(1, 5)]], [(clip, 6), (Clip(50), 5)])

    # stays: a menu that stays when its playlist ends: the movie object does nothing more
    disc(out / 'stays', [[play_playlist(0)], [play_playlist(1), jump_object(1)]],
         [[(0, 6)], [(1, 5)]], [(clip, 6), (Clip(50), 5)])

    # auto: a page whose button acts by itself: it goes to the second item, five seconds before the first ends;
    # the page after it is of what is left out
    clip = Clip(100)
    clip.put(20, display_set([(1, button(1, 100, [link_item(1)], auto=True))], 1, 0), seconds(5))
    clip.put(60, page(500, 1), seconds(8))
    second = Clip(50)
    second.put(10, page(900), seconds(2))
    disc(out / 'auto', [[play_playlist(0), jump_object(0)], [play_playlist(1), jump_object(1)]],
         [[(0, 10), (1, 5)], [(1, 5)]], [(clip, 10), (second, 5)])

    # items: a menu with a page in each of two items
    clip = Clip(30)
    clip.put(0, page(100), seconds(2))
    second = Clip(50)
    second.put(0, page(500), seconds(1))
    disc(out / 'items', [[play_playlist(0), jump_object(0)], [play_playlist(0), jump_object(1)]],
         [[(0, 3), (1, 5)]], [(clip, 3), (second, 5)])

    # many: more pages than what a menu has any use for, one a second
    clip = Clip(480)
    for n in range(40):
        clip.put(n * 12, page(100 + n, n), seconds(n + 8))
    disc(out / 'many', [[play_playlist(0), jump_object(0)], [play_playlist(1), jump_object(1)]],
         [[(0, 48)], [(1, 5)]], [(clip, 48), (Clip(50), 5)])

# playlists whose menu is not the one of their first play item, or not all of it: a clip of 5 s without a menu, and
# menus of one page each, at 0 s
def make_streams(out):
    out = Path(out)
    objects = [[play_playlist(0), jump_object(0)], [play_playlist(1), jump_object(1)]]
    blank, end = Clip(50), [(0, 5, [])]
    again = [jump_object(0)]
    def menu(at, pid=IG_PID, **buttons):
        clip = Clip(60)
        clip.put(0, page(at, **buttons), seconds(0), pid=pid)
        return clip
    one, two = menu(100, first=again), menu(500)
    here = [(IG_PID, 0)]

    # late: the second item has the first menu, in the film; latesub, in a sub-path that goes with that item
    disc(out / 'late', objects, [[(0, 5, []), (1, 6)], end], [(blank, 5), (one, 6)])
    disc(out / 'latesub', objects, [([(0, 5, []), (0, 5, here)], [[(1, 0, 6, 1)]]), end], [(blank, 5), (one, 6)])

    # each item has its own: a sub-path for each, and one sub-path with a play for each
    three = [(blank, 5), (one, 6), (two, 6)]
    paths = ([(0, 5, here), (0, 5, [(IG_PID, 1)])], [[(1, 0, 6, 0)], [(2, 0, 6, 1)]])
    plays = [[(1, 0, 6, 0), (2, 0, 6, 1)]]
    disc(out / 'eachpath', objects, [paths, end], three)
    disc(out / 'eachplay', objects, [([(0, 5, here), (0, 5, here)], plays), end], three)
    # the same, played from its second item on
    disc(out / 'from', [[play_from_item(0, 1), jump_object(0)], objects[1]], [paths, end], three)
    # skip: the button of the first goes to the second item
    disc(out / 'skip', objects, [([(0, 5, here), (0, 5, here)], plays), end],
         [(blank, 5), (menu(100, first=[link_item(1)]), 6), (two, 6)])

    # inside: the menu of the second item begins at 3 s of its clip, after another one that is not for it
    other = Clip(60)
    other.put(0, page(900), seconds(0))
    other.put(30, page(500), seconds(3))
    disc(out / 'inside', objects, [([(0, 5, here), (0, 5, here)], [[(1, 0, 6, 0), (2, 3, 6, 1)]]), end],
         [(blank, 5), (one, 6), (other, 6, (0, 3))])

    # pids: each item has its menu in the film, with another PID; the first ends with a page that is not whole,
    # in the first piece of an object with the number of one of the next menu
    first = Clip(50)
    first.put(0, page(100, first=again), seconds(0))
    first.put(45, page(900, 1)[:2] + [(0x15, be(2, 1) + b'\0\x80' + be(3, 4000) + bytes(90))], seconds(4))
    disc(out / 'pids', objects, [[(0, 5), (1, 6, [(0x1401,)])], end], [(first, 5), (menu(500, pid=0x1401), 6)])

    # gap: the second item has no menu; same: it has the one of the first, in a sub-path
    disc(out / 'gap', objects, [[(1, 3), (0, 5, [])], end], [(blank, 5), (one, 6)])
    disc(out / 'same', objects, [([(0, 5, here), (0, 5, here)], [[(1, 0, 6, 0)]]), end], [(blank, 5), (one, 6)])

    # choose: the button of the menu chooses the second of the two menus of its item, which are in the film or in a
    # sub-path each
    both = Clip(60)
    both.put(0, page(100, first=[choose_menu(2)]), seconds(0))
    both.put(30, page(500), seconds(3), pid=0x1401)
    disc(out / 'choose', objects, [[(1, 6, [(IG_PID,), (0x1401,)])], end], [(blank, 5), (both, 6)])
    disc(out / 'choosesub', objects,
         [([(0, 5, [(IG_PID, 0), (IG_PID, 1)])], [[(1, 0, 6, 0)], [(2, 0, 6, 0)]]), end],
         [(blank, 5), (menu(100, first=[choose_menu(2)]), 6), (two, 6)])

make(sys.argv[1])
make_streams(sys.argv[1])
print('MENUTIMING-DISCS made')
