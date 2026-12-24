# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Subtitles (PG) for the discs of pipdisc.py, added to a clip of ffmpeg: rows of 16 squares, black and white, that are a
number, as those of the pictures. The numbers of a stream are its base and the second that they are shown at"""
import struct

SIZE = 32  # of a square
SHOWN = 0.75  # of each second


def crc32(data):
    crc = 0xFFFFFFFF
    for b in data:
        crc ^= b << 24
        for _ in range(8):
            crc = (crc << 1 ^ 0x04C11DB7) & 0xFFFFFFFF if crc & 0x80000000 else crc << 1
    return struct.pack('>I', crc)


def display_set(n, x, y, count, width, height):
    """the segments that show a number at a place; n None: that show nothing"""
    def segment(kind, body):
        return bytes([kind]) + struct.pack('>H', len(body)) + body
    w = 16 * SIZE
    objects = b'' if n is None else struct.pack('>HBBHH', 0, 0, 0, x, y)
    parts = [segment(0x16, struct.pack('>HHBHBBBB', width, height, 0x10, count & 0xFFFF, 0 if n is None else 0x80, 0, 0, len(objects) // 8) + objects),
             segment(0x17, struct.pack('>BBHHHH', 1, 0, x, y, w, SIZE))]
    if n is not None:
        parts.append(segment(0x14, bytes([0, 0, 1, 16, 128, 128, 255, 2, 235, 128, 128, 255])))
        line = b''.join(bytes([0, 0x80 | SIZE, 2 if n >> (15 - b) & 1 else 1]) for b in range(16)) + b'\0\0'
        data = line * SIZE
        parts.append(segment(0x15, struct.pack('>HBB', 0, 0, 0xC0) + (len(data) + 4).to_bytes(3, 'big') + struct.pack('>HH', w, SIZE) + data))
    return parts + [segment(0x80, b'')]


def pes(body, pts):
    t = lambda v, mark: bytes([mark << 4 | (v >> 29 & 14) | 1, v >> 22 & 255, (v >> 14 & 254) | 1, v >> 7 & 255, (v << 1 & 254) | 1])
    head = bytes([0x84, 0x80, 5]) + t(pts, 2)
    return b'\0\0\1\xBD' + struct.pack('>H', len(head) + len(body)) + head + body


def add(data, eps, streams, zero, width, height):
    """data: a clip of 192 bytes a packet; eps: its entry points; streams: (PID, base, x, y, seconds) of each; zero: when second 0 is on
    its clock (1/90000 s). (the clip, its entry points)"""
    sets = []
    for pid, base, x, y, seconds in streams:
        for s in seconds:
            for at, n in ((s, base + s), (s + SHOWN, None)):
                sets.append((zero + round(at * 90000), pid, b''.join(b'%4d' % len(p) + p for p in
                                                                    display_set(n, x, y, 2 * s + (n is None), width, height))))
    sets.sort(key=lambda v: v[0])
    out, where, count, video = bytearray(), {}, {pid: 0 for pid, *_ in streams}, None
    wanted = {spn: pts for pts, spn in eps}

    def put(arrival, at, pid, parts):
        while parts:
            size = int(parts[:4])
            left, first = pes(parts[4:4 + size], at), True
            parts = parts[4 + size:]
            while left:
                part, left = left[:184], left[184:]
                head = [0x47, (0x40 if first else 0) | pid >> 8, pid & 255, 0x10 | count[pid]]
                if len(part) < 184:
                    fill = 183 - len(part)
                    head[3] |= 0x20
                    part = bytes([fill]) + (b'\0' + b'\xFF' * (fill - 1) if fill else b'') + part
                out.extend(arrival + bytes(head) + part)
                count[pid] = count[pid] + 1 & 15
                first = False

    for spn in range(len(data) // 192):
        p = bytearray(data[192 * spn:192 * spn + 192])
        pid, start = (p[5] & 0x1F) << 8 | p[6], p[5] & 0x40
        if pid == 0x1FFF and spn > len(data) // 192 - 32:
            continue  # (what the clip was filled up with)
        at = 8 + (p[8] + 1 if p[7] & 0x20 else 0)
        if pid == 0x0100 and start:
            s = at + 1 + p[at]
            end = s + 3 + ((p[s + 1] & 0x0F) << 8 | p[s + 2]) - 4
            more = b''.join(bytes([0x90, 0xE0 | q >> 8, q & 255, 0xF0, 0]) for q in count)
            size = end - s - 3 + 4 + len(more)
            p[s + 1:s + 3] = bytes([p[s + 1] & 0xF0 | size >> 8, size & 255])
            body = bytes(p[s:end]) + more
            p[s:] = (body + crc32(body)).ljust(192 - s, b'\xFF')
            assert len(p) == 192
        if start and pid not in (0, 0x0100, 0x1001) and p[at:at + 3] == b'\0\0\1' and p[at + 3] >> 4 == 0xE and (video or pid) == pid:
            video = pid
            h = p[at + 14:at + 19] if p[at + 7] & 0x40 else p[at + 9:at + 14]
            dts = (h[0] >> 1 & 7) << 30 | h[1] << 22 | (h[2] >> 1) << 15 | h[3] << 7 | h[4] >> 1
            # a second before its time, as the video is read then
            while sets and sets[0][0] - 90000 <= dts:
                put(bytes(p[:4]), *sets.pop(0))
        if spn in wanted:
            where[spn] = len(out) // 192
        out += p
    while len(out) % 6144:
        out += b'\0\0\0\0\x47\x1F\xFF\x10' + b'\xFF' * 184
    return bytes(out), [(pts, where[spn]) for pts, spn in eps]
