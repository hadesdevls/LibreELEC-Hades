#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# pipdisc.py <ffmpeg> <out dir> [seconds]: Blu-ray folders of our own with a picture-in-picture commentary inside
# the clip of the film (sub-path of type 7), for the picture-in-picture bench of tools/regress/pip. Nothing here
# comes from a published disc.
#
# The clip: a film of 1280x720 at 24000/1001 (MPEG-2) with AC-3 5.1, and from second 10 to second 40 a second video
# of 720x480 (MPEG-2, PID 0x1B00) and a second sound (E-AC-3 2.0, PID 0x1A00, stream type 0xA1). Each picture of
# both carries its number in 16 black or white squares, so a capture says which picture of each was on the screen; each
# sound has a burst of 50 ms at every whole second (the film 1 kHz, the commentary 3 kHz), so a recording says
# where each was.
#
# The discs (the same clip, other playlists):
#   window   placed at (800,80) at half its size, at (80,400) at half from second 20, at its size at (520,130)
#            from second 30
#   luma     at its size at (40,220), what is as dark as luma 32 or darker transparent
#   off      as window, the disc does not turn it on
#   late     as window, with the commentary (video and sound) one picture late in the clip: what the bench must see
#   plain    the clip with no secondary stream in the playlist and none in the file (the same film and sound)
#   change   as plain, the film's AC-3 has two channels for 20.48 s and six from there on
#   mono     as window, the film's AC-3 has one channel, near full scale
#   masked   as off, and the playlist forbids the user to turn a secondary stream on: libbluray leaves it to the
#            player, as with the sound and the subtitles, and Kodi does not enforce it
#   several  as off, with five commentaries at once, each at its own place: 1, the one of window; 2, 480i of 59.94
#            fields, with a bar that moves with each field, and a second sound (2 kHz) that says how loud the film is to
#            be with it (-12 dB; from second 25, -20 dB and itself -6 dB); 3, H.264 of 352x240; 4, VC-1 of 720x480 at half
#            its size; 5, 576i of 50 fields. H.264 and VC-1 are made by pipcodec.py
#   apart    as window, with the commentary in a file of its own (a sub-path of type 5), whose clock begins elsewhere
#   parts    as apart, in two parts: 8 seconds of one file and, 4 seconds later, 12 of another, from the middle of it
#   own      as apart, with a clock of its own (type 6): 6 seconds that repeat, at (800,80) and, from its second 3, at
#            (80,400), with subtitles in its file. The disc does not turn it on
#   text     as apart, with subtitles (pippgs.py): of the film, English and Spanish; of the commentary, English in its file and
#            Spanish in the film's. The disc turns on the English ones of the commentary
import os
import struct
import subprocess
import sys

import numpy as np

import pipcodec
import pippgs
from PIL import Image, ImageDraw, ImageFont

FF, OUT = sys.argv[1], sys.argv[2]
SECS = int(sys.argv[3]) if len(sys.argv) > 3 else 60
W, H, PW, PH = 1280, 720, 720, 480
NUM, DEN = 24000, 1001
PIP_FROM, PIP_TO = 10, 40
FILM = SECS * NUM // DEN
# the pictures of the commentary start with the picture of the film nearest second 10, at its time
FIRST = round(PIP_FROM * NUM / DEN)
PIPS = round(PIP_TO * NUM / DEN) - FIRST
RATE = 48000


def font(size):
    for name in ('DejaVuSans-Bold.ttf', 'DejaVuSans.ttf', 'LiberationSans-Bold.ttf'):
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            pass
    return ImageFont.load_default(size)


def number(draw, n, x, y, s):
    for b in range(16):
        on = n >> (15 - b) & 1
        draw.rectangle((x + b * s, y, x + b * s + s - 1, y + s - 1), fill=(235, 235, 235) if on else (16, 16, 16))


def film_pictures():
    big, small = font(64), font(30)
    yy, xx = np.mgrid[0:H, 0:W]
    base = np.stack([40 + 90 * xx / W, 50 + 60 * yy / H, 120 - 70 * yy / H], -1).astype(np.uint8)
    for n in range(FILM):
        im = Image.fromarray(base)
        d = ImageDraw.Draw(im)
        a = (n * 6) % (W - 160)
        d.ellipse((a, 470, a + 150, 620), fill=(220, 160, 60))
        d.rectangle((0, 640, W, 720), fill=(30, 45, 30))
        d.text((60, 120), 'PELICULA', font=big, fill=(235, 235, 235))
        d.text((60, 200), '%06.2f s   imagen %d' % (n * DEN / NUM, n), font=small, fill=(235, 235, 235))
        number(d, n, 64, 40, 32)
        yield np.asarray(im).tobytes()


def pip_pictures():
    big, small = font(56), font(30)
    for n in range(PIPS):
        m = n + FIRST
        im = Image.new('RGB', (PW, PH), (0, 0, 0))
        d = ImageDraw.Draw(im)
        d.ellipse((290, 130, 430, 290), fill=(214, 170, 140))
        d.rounded_rectangle((210, 290, 510, 480), 60, fill=(60, 110, 190))
        o = 10 + int(8 * np.sin(n / 3.0))
        d.ellipse((335, 235 - o // 2, 385, 235 + o // 2), fill=(120, 40, 40))
        d.text((40, 60), 'COMENTARIO', font=big, fill=(240, 200, 60))
        d.text((40, 430), 'imagen %d' % m, font=small, fill=(235, 235, 235))
        number(d, m, 40, 16, 32)
        yield np.asarray(im).tobytes()


def field_pictures(height, fields, count):
    """interlaced pictures, the top field first: the bar is 8 pixels further in each field"""
    d0 = font(48)
    for n in range(count):
        im = Image.new('RGB', (PW, height), (24, 40, 60))
        d = ImageDraw.Draw(im)
        number(d, n + 256, 40, 16, 32)
        d.text((40, height - 80), '%di  imagen %d' % (height, n), font=d0, fill=(235, 235, 235))
        a = np.asarray(im).copy()
        for f in range(2):
            x = (2 * n + f) * 8 % (PW - 60)
            a[120 + f:height - 120:2, x:x + 40] = (235, 235, 235)
        yield a.tobytes()


def yuv(rgb):
    """BT.601, limited range, 4:2:0"""
    c = rgb.astype(np.float32)
    y = 16 + (65.481 * c[..., 0] + 128.553 * c[..., 1] + 24.966 * c[..., 2]) / 255
    u = 128 + (-37.797 * c[..., 0] - 74.203 * c[..., 1] + 112 * c[..., 2]) / 255
    v = 128 + (112 * c[..., 0] - 93.786 * c[..., 1] - 18.214 * c[..., 2]) / 255
    half = lambda p: p.reshape(p.shape[0] // 2, 2, p.shape[1] // 2, 2).mean((1, 3))
    return [np.rint(p).astype(np.uint8) for p in (y, half(u), half(v))]


def h264_pictures():
    for n in range(PIPS):
        im = Image.new('RGB', (352, 240), (50, 70, 40))
        d = ImageDraw.Draw(im)
        number(d, n + FIRST, 48, 16, 16)
        d.text((48, 100), 'H.264 %d' % (n + FIRST), font=font(40), fill=(240, 200, 60))
        yield yuv(np.asarray(im))


def vc1_pictures():
    """in blocks of 8x8: a picture an eighth of the size of the video, its colours a sixteenth"""
    for n in range(PIPS):
        a = np.full((PH // 8, PW // 8, 3), (80, 40, 70), np.uint8)
        for b in range(16):
            a[2:6, 6 + 4 * b:10 + 4 * b] = 235 if n + FIRST >> (15 - b) & 1 else 16
        x = n % 60
        a[30:40, x:x + 10] = (60, 180, 90)
        yield yuv(a)


def pcm(path, channels, seconds, tone, level, start):
    t = np.arange(int(seconds * RATE)) / RATE
    s = 0.02 * np.sin(2 * np.pi * (tone / 5) * t)
    abst = t + start
    burst = (abst % 1.0) < 0.05
    s = np.where(burst, level * np.sin(2 * np.pi * tone * abst), s)
    out = np.zeros((len(t), channels), np.float32)
    out[:, :2] = s[:, None]
    (out * 32767).astype('<i2').tofile(path)


def encode(args, frames=None):
    p = subprocess.Popen([FF, '-hide_banner', '-loglevel', 'error', '-y'] + args,
                         stdin=subprocess.PIPE if frames else subprocess.DEVNULL)
    if frames:
        for f in frames:
            p.stdin.write(f)
        p.stdin.close()
    if p.wait():
        sys.exit('ffmpeg failed: ' + ' '.join(args))


def first_time(path):
    """the presentation time of the first picture of a transport stream, in seconds"""
    d = open(path, 'rb').read(188 * 2000)
    times = []
    for o in range(0, len(d) - 187, 188):
        at = o + 4 + (d[o + 4] + 1 if d[o + 3] & 0x20 else 0)
        if d[o + 1] & 0x40 and d[at:at + 3] == b'\0\0\1' and d[at + 3] >> 4 == 0xE:
            h = d[at + 9:at + 14]
            times.append((h[0] >> 1 & 7) << 30 | h[1] << 22 | (h[2] >> 1) << 15 | h[3] << 7 | h[4] >> 1)
    return min(times[:8]) / 90000


def mux(work, name, videos, sounds, late=0, sound='film.ac3', alone=None):
    """The m2ts of ffmpeg, the stream types of its second sounds those of a disc; (bytes, entry points, first pts, last pts).
    alone: only the commentary, from that second on"""
    raw = os.path.join(work, name + '.raw.m2ts')
    # the pictures were given times by a transport stream of ffmpeg, which does not begin at 0; the sounds begin with them
    start = first_time(work + '/film.m2v.ts')
    a = ['-i', work + '/film.m2v.ts', '-itsoffset', '%.6f' % start, '-i', work + '/' + sound]
    off = (FIRST + late) * DEN / NUM if alone is None else alone
    for v in videos:
        a += ['-itsoffset', '%.9f' % (off + start - first_time(work + '/' + v)), '-i', work + '/' + v]
    for s in sounds:
        a += ['-itsoffset', '%.6f' % (off + start), '-i', work + '/' + s]
    order = [(0, 0x1011)] + [(2 + i, 0x1B00 + i) for i in range(len(videos))]
    order += [(1, 0x1100)] + [(2 + len(videos) + i, 0x1A00 + i) for i in range(len(sounds))]
    if alone is not None:
        order = [x for x in order if x[0] > 1]
    m = [x for i, _ in order for x in ('-map', '%d:0' % i)]
    ids = [pid for _, pid in order]
    m += [x for i, pid in enumerate(ids) for x in ('-streamid', '%d:%d' % (i, pid))]
    encode(a + m + ['-c', 'copy', '-copyts', '-f', 'mpegts', '-mpegts_m2ts_mode', '1', '-max_interleave_delta', '0', raw])
    d = bytearray(open(raw, 'rb').read())
    eps, pts0, pts1 = [], None, None
    clock = []
    for o in range(0, len(d) - 191, 192):
        t = o + 4
        pid = (d[t + 1] & 0x1F) << 8 | d[t + 2]
        start = d[t + 1] & 0x40
        at = t + 4 + (d[t + 4] + 1 if d[t + 3] & 0x20 else 0)
        if d[t + 3] & 0x20 and d[t + 4] and d[t + 5] & 0x10:
            h = d[t + 6:t + 12]
            clock.append((o // 192, (h[0] << 25 | h[1] << 17 | h[2] << 9 | h[3] << 1 | h[4] >> 7) * 300 + ((h[4] & 1) << 8 | h[5])))
        if pid == 0x0100 and start:
            s = at + 1 + d[at]
            length = (d[s + 1] & 0x0F) << 8 | d[s + 2]
            p, end = s + 12 + ((d[s + 10] & 0x0F) << 8 | d[s + 11]), s + 3 + length - 4
            while p < end:
                es = (d[p + 1] & 0x1F) << 8 | d[p + 2]
                if 0x1A00 <= es <= 0x1A1F:
                    d[p] = 0xA1
                p += 5 + ((d[p + 3] & 0x0F) << 8 | d[p + 4])
            crc = 0xFFFFFFFF
            for b in d[s:end]:
                crc ^= b << 24
                for _ in range(8):
                    crc = (crc << 1 ^ 0x04C11DB7) & 0xFFFFFFFF if crc & 0x80000000 else crc << 1
            d[end:end + 4] = struct.pack('>I', crc)
        elif pid == ids[0] and start:
            h = d[at + 9:at + 14]
            pts = (h[0] >> 1 & 7) << 30 | h[1] << 22 | (h[2] >> 1) << 15 | h[3] << 7 | h[4] >> 1
            pts0 = pts if pts0 is None else min(pts0, pts)
            pts1 = pts if pts1 is None else max(pts1, pts)
            if d[t + 3] & 0x20 and d[t + 4] and d[t + 5] & 0x40:
                eps.append((pts, o // 192))
    # when each packet arrives: ffmpeg writes no time of any use there without a fixed rate
    arrive = np.interp(np.arange(len(d) // 192), *zip(*clock)).astype(np.int64) & 0x3FFFFFFF
    np.frombuffer(d, np.uint8).reshape(-1, 192)[:, :4] = arrive.astype('>u4').view(np.uint8).reshape(-1, 4)
    while len(d) % 6144:
        d += b'\0\0\0\0\x47\x1F\xFF\x10' + b'\xFF' * 184
    return bytes(d), eps, pts0, pts1 + 90000 * DEN // NUM


def u(n, v):
    return int(v).to_bytes(n, 'big')


def stream_attr(coding, a, b=None, lang=b''):
    body = u(1, coding) + u(1, a << 4 | b) + lang
    return body


def clpi(eps, packets, t0, t1, pip, film=True, texts=()):
    streams = [(0x1011, u(1, 2) + u(1, 0x51) + u(1, 0x30) + b'\0\0'), (0x1100, u(1, 0x81) + u(1, 0x61) + b'eng')] if film else []
    streams += [(0x1B00 + i, bytes([coding, form]) + u(1, 0x30) + b'\0\0') for i, (coding, form, _) in enumerate(pip)]
    streams += [(0x1A00 + i, u(1, 0xA1) + u(1, 0x31) + b'eng') for i in range(max((a for _, _, a in pip), default=0))]
    streams += [(pid, u(1, 0x90) + lang) for pid, lang in texts]
    seq = b'\0' + u(1, 1) + u(4, 0) + u(1, 1) + u(1, 0) + u(2, 0x1001) + u(4, 0) + u(4, t0) + u(4, t1)
    prog = b'\0' + u(1, 1) + u(4, 0) + u(2, 0x0100) + u(1, len(streams)) + u(1, 0)
    for pid, attr in streams:
        attr = attr.ljust(21, b'\0')
        prog += u(2, pid) + u(1, len(attr)) + attr
    # the entry points: a coarse entry for each new pts (>> 19) or spn (>> 17), a fine one for each
    coarse, fine, last = [], [], None
    for pts, spn in eps:
        key = (pts >> 19, spn >> 17)
        if key != last:
            coarse.append(u(8, len(fine) << 46 | (pts >> 19 & 0x3FFF) << 32 | spn))
            last = key
        fine.append(u(4, 1 << 28 | (pts >> 9 & 0x7FF) << 17 | spn & 0x1FFFF))
    ep = u(4, 4 + 8 * len(coarse)) + b''.join(coarse) + b''.join(fine)
    entry = streams[0][0] << 80 | 1 << 66 | len(coarse) << 50 | len(fine) << 32 | (2 + 12)
    head = b'\0' + u(1, 1) + u(12, entry)
    cpi = u(2, 1) + head + ep
    info = u(2, 0) + u(1, 1) + u(1, 1) + u(4, 0) + u(4, 6000000) + u(4, packets) + bytes(128)
    info += u(2, 30) + (u(1, 0x80) + b'HDMV').ljust(30, b'\0')
    out = b'HDMV0200' + bytes(20) + bytes(12)
    parts = [u(4, len(p)) + p for p in (info, seq, prog, cpi, b'')]
    at, addr = 40, []
    for p in parts:
        addr.append(at)
        at += len(p)
    return b'HDMV0200' + b''.join(u(4, a) for a in addr[1:]) + u(4, 0) + bytes(12) + b''.join(parts)


def entry(stream, attr):
    return u(1, len(stream)) + stream + u(1, len(attr)) + attr


def playlist(t0, t1, pip, blocks, masked, apart=None, texts=((), ())):
    sounds = max((a for _, _, a in pip), default=0)
    video = entry((u(1, 1) + u(2, 0x1011)).ljust(9, b'\0'), (u(1, 2) + u(1, 0x51)).ljust(5, b'\0'))
    audio = entry((u(1, 1) + u(2, 0x1100)).ljust(9, b'\0'), u(1, 0x81) + u(1, 0x61) + b'eng')
    sec = b''
    where = u(1, 2) + u(2, 0) if apart else u(1, 3) + u(1, 0)  # its sub-path, and which of the clips of that
    for i in range(sounds):  # each goes with the film's first sound
        sec += entry((where + u(2, 0x1A00 + i)).ljust(9, b'\0'), u(1, 0xA1) + u(1, 0x31) + b'eng') + u(2, 0x0100) + u(2, 0x0100)
    for i, (coding, form, sound) in enumerate(pip):  # ... and each video with one of them
        sec += entry((where + u(2, 0x1B00 + i)).ljust(9, b'\0'), bytes([coding, form]).ljust(5, b'\0'))
        refs = bytes(range(len(texts[0]) + 1, len(texts[0]) + len(texts[1]) + 1))  # ... and all of its subtitles
        sec += u(2, 0x0100) + bytes([sound, 0]) + bytes([len(refs), 0]) + refs + bytes(len(refs) % 2)
    text = b''
    for own, pid, lang in [(False, *v) for v in texts[0]] + list(texts[1]):
        text += entry(((u(1, 2) + u(2, 0) if own else u(1, 1)) + u(2, pid)).ljust(9, b'\0'), (u(1, 0x90) + lang).ljust(5, b'\0'))
    stn = u(2, 0) + bytes([1, 1, len(texts[0]), 0, sounds, len(pip), len(texts[1]), 0]) + bytes(4) + video + audio + text + sec
    item = b'00001M2TS' + u(2, 1) + u(1, 0) + u(4, t0) + u(4, t1) + u(8, 0xF << 32 if masked else 0) + u(1, 0) + u(1, 0) + u(2, 0) + u(2, len(stn)) + stn
    subs = b''
    if pip:
        a, b = t0 + FIRST * 45000 * DEN // NUM, t0 + (FIRST + PIPS) * 45000 * DEN // NUM
        kind, repeat, parts = (apart['type'], apart['repeat'], apart['parts']) if apart else (7, 0, [('00001', a, b, a - t0)])
        body = b'\0' + u(1, kind) + u(2, repeat) + b'\0' + u(1, len(parts))
        for clip, a, b, at in parts:
            si = clip.encode() + b'M2TS' + u(4, 1 << 1) + u(1, 0) + u(4, a) + u(4, b) + u(2, 0) + u(4, t0 + at)
            body += u(2, len(si)) + si
        subs = u(4, len(body)) + body
    pl = u(2, 0) + u(2, 1) + u(2, 1 if pip else 0) + u(2, len(item)) + item + subs
    pl = u(4, len(pl)) + pl
    marks = b''.join(u(1, 0) + u(1, 1) + u(2, 0) + u(4, t0 + 45000 * s) + u(2, 0xFFFF) + u(4, 0) for s in range(0, SECS, 10))
    marks = u(4, 2 + len(marks)) + u(2, len(marks) // 14) + marks
    app = b'\0' + u(1, 1) + u(2, 0) + bytes(8) + u(2, 0)
    app = u(4, len(app)) + app
    ext = b''
    if blocks:
        heads, datas = b'', b''
        base = 4 + 2 + 14 * len(blocks)
        for b in blocks:
            flags = b['timeline'] << 12 | (1 if b['luma'] is not None else 0) << 11 | b.get('trick', 0) << 10
            heads += u(2, 0) + u(1, b.get('video', 1)) + b'\0' + u(2, flags) + u(1, 0) + u(1, b['luma'] or 0) + u(2, 0) + u(4, base + len(datas))
            datas += u(2, len(b['data']))
            for s, x, y, scale in b['data']:
                at = t0 + FIRST * 45000 * DEN // NUM + (s - PIP_FROM) * 45000 if b['timeline'] == 1 else b['from'] + s * 45000
                datas += u(4, at) + u(4, x << 20 | y << 8 | scale << 4)
        meta = u(2, len(blocks)) + heads + datas
        meta = u(4, len(meta)) + meta
        ext = u(4, 24) + u(3, 0) + u(1, 1) + u(2, 1) + u(2, 1) + u(4, 24) + u(4, len(meta)) + meta
        ext = u(4, len(ext)) + ext
    at = 40 + len(app)
    return b'MPLS0200' + u(4, at) + u(4, at + len(pl)) + u(4, at + len(pl) + len(marks) if ext else 0) + bytes(20) + app + pl + marks + ext


def cmd(ops, grp, sub, imm1, imm2, branch=0, setopt=0, dst=0, src=0):
    return bytes([ops << 5 | grp << 3 | sub, imm1 << 7 | imm2 << 6 | branch, 0, setopt]) + u(4, dst) + u(4, src)


def objects(on):
    prog = []
    if on:
        # SetSecondaryStream: video 1 shown, audio 1 heard
        # (on: a number, of the subtitles that it turns on too)
        prog.append(cmd(2, 2, 1, 1, 1, setopt=6, dst=0xC0000001, src=0xC0010000 | (0 if on is True else 0xE000 | on)))
    prog.append(cmd(1, 0, 2, 1, 0, dst=1))      # PlayPL 1
    body = u(4, 0) + u(2, 1) + u(2, 0x8000) + u(2, len(prog)) + b''.join(prog)
    return b'MOBJ0200' + bytes(32) + u(4, len(body)) + body


def index():
    obj = u(4, 1 << 30) + u(2, 0) + u(2, 0) + bytes(4)
    title = u(4, 1 << 30) + u(2, 0) + u(2, 0) + bytes(4)
    body = obj + obj + u(2, 1) + title
    app = u(4, 34) + bytes([0, 0x51]) + bytes(32)
    return b'INDX0200' + u(4, 40 + len(app)) + u(4, 0) + bytes(24) + app + u(4, len(body)) + body


def disc(name, clip, eps, pts0, pts1, pip, blocks, on, masked=False, apart=None, texts=((), ())):
    """texts: the subtitles of the film, (PID, language), and those of the commentary, (whether they are in its file, PID, language)"""
    root = os.path.join(OUT, name)
    for sub in ('STREAM', 'CLIPINF', 'PLAYLIST', 'BACKUP'):
        os.makedirs(os.path.join(root, 'BDMV', sub), exist_ok=True)
    clips = {'00001': (clip, eps, pts0, pts1)} | (apart['clips'] if apart else {})
    for number, (clip, *_) in clips.items():
        m2ts = os.path.join(root, 'BDMV/STREAM/%s.m2ts' % number)
        if os.path.exists(m2ts):
            os.unlink(m2ts)
        os.link(clip, m2ts)
    inside = {n == '00001': [v[-2:] for v in ([] if n != '00001' else list(texts[0])) + [v for v in texts[1] if v[0] == (n != '00001')]] for n in clips}
    files = [('CLIPINF/%s.clpi' % number, clpi(e, os.path.getsize(c) // 192, a // 2, b // 2, [] if apart and number == '00001' else pip,
                                               number == '00001', inside[number == '00001'])) for number, (c, e, a, b) in clips.items()]
    for path, data in files + [('PLAYLIST/00001.mpls', playlist(pts0 // 2, pts1 // 2, pip, blocks, masked, apart, texts)), ('index.bdmv', index()),
                               ('MovieObject.bdmv', objects(on))]:
        with open(os.path.join(root, 'BDMV', path), 'wb') as f:
            f.write(data)


def main():
    work = os.path.join(OUT, 'es')
    os.makedirs(work, exist_ok=True)
    rate = '%d/%d' % (NUM, DEN)
    enc = ['-c:v', 'mpeg2video', '-g', '12', '-bf', '2', '-flags', '+cgop', '-sc_threshold', '1000000000', '-pix_fmt', 'yuv420p']
    bt709 = ['-vf', 'scale=out_color_matrix=bt709:out_range=tv', '-colorspace', 'bt709', '-color_primaries', 'bt709', '-color_trc', 'bt709']
    bt601 = ['-vf', 'scale=out_color_matrix=smpte170m:out_range=tv', '-colorspace', 'smpte170m', '-color_primaries', 'smpte170m',
             '-color_trc', 'smpte170m', '-aspect', '16:9']
    if os.environ.get('PIPDISC_KEEP') and os.path.exists(work + '/pip2.eac3'):
        return discs(work)
    encode(['-f', 'rawvideo', '-pix_fmt', 'rgb24', '-s', '%dx%d' % (W, H), '-r', rate, '-i', 'pipe:0'] + bt709 + enc +
           ['-b:v', '9M', '-maxrate', '15M', '-bufsize', '4M', '-f', 'mpegts', work + '/film.m2v.ts'], film_pictures())
    encode(['-f', 'rawvideo', '-pix_fmt', 'rgb24', '-s', '%dx%d' % (PW, PH), '-r', rate, '-i', 'pipe:0'] + bt601 + enc +
           ['-b:v', '3M', '-maxrate', '6M', '-bufsize', '2M', '-f', 'mpegts', work + '/pip.m2v.ts'], pip_pictures())
    pcm(work + '/film.pcm', 6, FILM * DEN / NUM, 1000, 0.25, 0)
    pcm(work + '/pip.pcm', 2, PIPS * DEN / NUM, 3000, 0.25, FIRST * DEN / NUM)
    encode(['-f', 's16le', '-ar', str(RATE), '-ac', '6', '-i', work + '/film.pcm', '-c:a', 'ac3', '-b:a', '448k', work + '/film.ac3'])
    encode(['-f', 's16le', '-ar', str(RATE), '-ac', '2', '-i', work + '/pip.pcm', '-c:a', 'eac3', '-b:a', '192k', work + '/pip.eac3'])

    # the other commentaries, and the film of one channel
    pcm(work + '/mono.pcm', 1, FILM * DEN / NUM, 1000, 0.95, 0)
    encode(['-f', 's16le', '-ar', str(RATE), '-ac', '1', '-i', work + '/mono.pcm', '-c:a', 'ac3', '-b:a', '192k', work + '/mono.ac3'])
    pcm(work + '/pip2.pcm', 2, PIPS * DEN / NUM, 2000, 0.25, FIRST * DEN / NUM)
    encode(['-f', 's16le', '-ar', str(RATE), '-ac', '2', '-i', work + '/pip2.pcm', '-c:a', 'eac3', '-b:a', '192k', work + '/pip2.raw.eac3'])
    with open(work + '/pip2.raw.eac3', 'rb') as f:
        raw = f.read()
    with open(work + '/pip2.eac3', 'wb') as f:
        for n, frame in enumerate(pipcodec.frames(raw)):
            f.write(pipcodec.mixed(frame, -12, 0) if FIRST * DEN / NUM + n * 1536 / RATE < 25 else pipcodec.mixed(frame, -20, -6))
    for lines, fps, matrix in ((480, (30000, 1001), 'smpte170m'), (576, (25, 1), 'bt470bg')):
        count = int(PIPS * DEN / NUM * fps[0] / fps[1])
        colours = ['-vf', 'scale=out_color_matrix=%s:out_range=tv:interl=1,setfield=tff' % matrix, '-colorspace', matrix, '-color_primaries', matrix, '-color_trc', matrix]
        encode(['-f', 'rawvideo', '-pix_fmt', 'rgb24', '-s', '%dx%d' % (PW, lines), '-r', '%d/%d' % fps, '-i', 'pipe:0'] + colours +
               ['-c:v', 'mpeg2video', '-g', '12', '-bf', '2', '-flags', '+cgop+ilme+ildct', '-field_order', 'tt', '-sc_threshold', '1000000000', '-pix_fmt',
                'yuv420p', '-aspect', '16:9', '-b:v', '5M', '-maxrate', '8M', '-bufsize', '2M', '-f', 'mpegts', work + '/pip%di.ts' % lines],
               field_pictures(lines, fps, count))
    step = 90000 * DEN / NUM
    for name, kind, units in (('h264', 0x1B, pipcodec.h264(h264_pictures(), 352, 240, 12, (NUM, DEN))),
                              ('vc1', 0xEA, pipcodec.vc1(vc1_pictures(), PW, PH, 1))):
        with open(work + '/pip.%s.ts' % name, 'wb') as f:
            f.writelines(pipcodec.transport(units, 0x100 + kind, kind, step))
    discs(work)


def discs(work):
    # AC-3 of two channels for 640 of its frames (20.48 s), then of six: the logos before a film
    parts = b''
    for i, a in enumerate((['-t', '20.48', '-i', work + '/film.pcm', '-c:a', 'ac3', '-b:a', '448k', '-ac', '2'],
                           ['-ss', '20.48', '-i', work + '/film.pcm', '-c:a', 'ac3', '-b:a', '448k'])):
        encode(['-f', 's16le', '-ar', str(RATE), '-ac', '6'] + a + [work + '/part.ac3'])
        d = open(work + '/part.ac3', 'rb').read()
        parts += d[:640 * 1792] if i == 0 else d
    with open(work + '/change.ac3', 'wb') as f:
        f.write(parts)
    one, five = ['pip.m2v.ts'], ['pip.m2v.ts', 'pip480i.ts', 'pip.h264.ts', 'pip.vc1.ts', 'pip576i.ts']
    clips = {}
    for name, videos, sounds, late, film, alone in (('both', one, ['pip.eac3'], 0, 'film.ac3', None), ('alone', [], [], 0, 'film.ac3', None),
                                                    ('late', one, ['pip.eac3'], 1, 'film.ac3', None), ('change', [], [], 0, 'change.ac3', None),
                                                    ('mono', one, ['pip.eac3'], 0, 'mono.ac3', None),
                                                    ('several', five, ['pip.eac3', 'pip2.eac3'], 0, 'film.ac3', None),
                                                    ('apart', one, ['pip.eac3'], 0, 'film.ac3', 600)):
        data, eps, pts0, pts1 = mux(work, name, videos, sounds, late, film, alone)
        path = os.path.join(work, name + '.m2ts')
        with open(path, 'wb') as f:
            f.write(data)
        clips[name] = (path, eps, pts0, pts1)
        print('clip %s: %d bytes, %d entry points, %.3f s to %.3f s' % (name, len(data), len(eps), pts0 / 90000, pts1 / 90000))
    # the numbers of the subtitles say of which they are
    for name, of, streams, zero in (
            ('filmtext', 'alone', [(0x12A0, 0x2000, 384, 560, range(1, SECS - 1)), (0x12A1, 0x3000, 384, 560, range(1, SECS - 1)),
                                   (0x12A2, 0x5000, 384, 610, range(PIP_FROM + 1, PIP_TO))], 0),
            ('aparttext', 'apart', [(0x12A0, 0x4000, 384, 610, range(PIP_FROM + 1, PIP_TO))], -FIRST * 90000 * DEN // NUM)):
        path, eps, pts0, pts1 = clips[of]
        data, eps = pippgs.add(open(path, 'rb').read(), eps, streams, pts0 + zero, W, H)
        path = os.path.join(work, name + '.m2ts')
        with open(path, 'wb') as f:
            f.write(data)
        clips[name] = (path, eps, pts0, pts1)
    window = [dict(timeline=1, luma=None, data=[(10, 800, 80, 2), (20, 80, 400, 2), (30, 520, 130, 1)])]
    luma = [dict(timeline=1, luma=32, data=[(10, 40, 220, 1)])]
    # (coding, format and rate, its sound)
    pip = [(2, 0x31, 1)]
    disc('window', *clips['both'], pip, window, True)
    disc('luma', *clips['both'], pip, luma, True)
    disc('late', *clips['late'], pip, window, True)
    disc('off', *clips['both'], pip, window, False)
    disc('masked', *clips['both'], pip, window, False, True)
    disc('mono', *clips['mono'], pip, window, True)
    disc('plain', *clips['alone'], [], [], False)
    disc('change', *clips['change'], [], [], False)
    several = window + [dict(timeline=1, luma=None, video=v, data=[(10, x, y, scale)])
                        for v, x, y, scale in ((2, 520, 130, 1), (3, 800, 80, 1), (4, 80, 400, 2), (5, 500, 100, 1))]
    disc('several', *clips['several'], [(2, 0x31, 1), (2, 0x14, 2), (0x1B, 0x31, 1), (0xEA, 0x31, 1), (2, 0x23, 1)], several, False)
    first, c0 = FIRST * 45000 * DEN // NUM, clips['apart'][2] // 2
    whole = dict(type=5, repeat=0, clips={'00002': clips['apart']}, parts=[('00002', c0, c0 + PIPS * 45000 * DEN // NUM, first)])
    disc('apart', *clips['alone'], pip, window, True, apart=whole)
    disc('parts', *clips['alone'], pip, window, True,
         apart=dict(type=5, repeat=0, clips={'00002': clips['apart'], '00003': clips['apart']},
                    parts=[('00002', c0, c0 + 8 * 45000, first), ('00003', c0 + 12 * 45000, c0 + 24 * 45000, first + 12 * 45000)]))
    texts = [(0x12A0, b'eng'), (0x12A1, b'spa')], [(True, 0x12A0, b'eng'), (False, 0x12A2, b'spa')]
    disc('text', *clips['filmtext'], pip, window, 3, apart=whole | dict(clips={'00002': clips['aparttext']}), texts=texts)
    disc('own', *clips['filmtext'], pip, [dict(timeline=2, luma=None, **{'from': c0}, data=[(0, 800, 80, 2), (3, 80, 400, 2)])], False,
         apart=dict(type=6, repeat=1, clips={'00002': clips['aparttext']}, parts=[('00002', c0, c0 + 6 * 45000, 0)]),
         texts=(texts[0], texts[1][:1]))
    print('film: %d pictures; commentary: %d pictures from picture %d' % (FILM, PIPS, FIRST))


main()
