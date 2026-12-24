#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Two clips of a transport stream with two Dolby Vision tracks, one after the other: what a player reads of a disc
whose title is several clips (the bytes of one clip after those of the other, each with the times of its own).

mkjoin.py <in.m2ts> <out.m2ts> <base pid> <layer pid> <first packets> <second packets>

Each clip is the start of the input, cut where every picture before the cut is presented before every one after it, in
both tracks (the first such place from the wanted number of access units on). The number of access units of each clip is
printed."""
import sys


def times(packet):
    """The presentation time of the PES packet that starts in this transport packet, or None."""
    at = 4
    if packet[3] & 0x20:
        at += 1 + packet[4]
    pes = packet[at:]
    if len(pes) < 14 or pes[:3] != b"\0\0\1" or not pes[7] & 0x80:
        return None
    p = pes[9:14]
    return (p[0] >> 1 & 7) << 30 | p[1] << 22 | (p[2] >> 1) << 15 | p[3] << 7 | p[4] >> 1


def main():
    source, out, base, layer = sys.argv[1], sys.argv[2], int(sys.argv[3], 0), int(sys.argv[4], 0)
    wanted = [int(a) for a in sys.argv[5:7]]
    with open(source, "rb") as f:
        data = f.read()
    size = 192 if data[4] == 0x47 and data[196] == 0x47 else 188
    head = size - 188
    starts = {base: [], layer: []}
    pids = []
    for at in range(0, len(data) - size + 1, size):
        packet = data[at + head : at + size]
        if packet[0] != 0x47:
            sys.exit("no transport packet at %d" % at)
        pid = (packet[1] & 0x1F) << 8 | packet[2]
        pids.append(pid)
        if pid in starts and packet[1] & 0x40:
            starts[pid].append((at, times(packet)))
    count = min(len(s) for s in starts.values())
    places = set(range(1, count))
    for pid in starts:
        pts = [t for _, t in starts[pid]][:count]
        if None in pts:
            sys.exit("an access unit without a time")
        before, most = [], -1
        for t in pts:
            before.append(most)
            most = max(most, t)
        after, least = [0] * count, 1 << 40
        for i in range(count - 1, -1, -1):
            least = min(least, pts[i])
            after[i] = least
        places &= {i for i in range(1, count) if before[i] < after[i]}
    with open(out, "wb") as f:
        for n in wanted:
            cut = min(i for i in places if i >= n)
            ends = {pid: starts[pid][cut][0] for pid in starts}
            last = max(ends.values())
            f.write(b"".join(data[i * size : (i + 1) * size] for i in range(last // size)
                             if i * size < ends.get(pids[i], last)))
            print(cut)


main()
