# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""One font out of two: Jost, and from Noto Sans the letters that Jost does not have.

Kodi in LibreELEC Hades looks for a missing letter in other fonts. As Team Kodi publishes it, Kodi shows an empty box: a
title in Greek or in Hebrew, and the whole of Kodi in those languages, needs a font that has them. Both are under the SIL
Open Font License 1.1, and so is this one, under a name of its own.

Jost keeps its glyphs, their numbers and its kerning. It is a variable font, with every weight between two, and Kodi draws
the one of a file and no other: here is a file for each weight that the skin writes with, whose outlines are the ones that
FreeType makes for that weight. The letters of Noto Sans come without their hinting programs, at the size at which their
capitals and those of Jost look the same.
"""
import struct

NAME = "Hades Sans"
WEIGHTS = {400: "Regular", 500: "Medium", 600: "SemiBold"}
SCALE = 0.96  # of the letters of Noto Sans: between what makes its capitals and what makes its small letters those of Jost
KEEP = ("GDEF", "GPOS", "GSUB", "OS/2", "gasp", "prep")


def tables(data):
    count = struct.unpack(">H", data[4:6])[0]
    out = {}
    for at in range(count):
        tag, _, offset, length = struct.unpack(">4sLLL", data[12 + 16 * at:28 + 16 * at])
        out[tag.decode()] = data[offset:offset + length]
    return out


class Font:
    def __init__(self, data):
        self.tables = tables(data)
        head, maxp = self.tables["head"], self.tables["maxp"]
        self.em = struct.unpack(">H", head[18:20])[0]
        self.count = struct.unpack(">H", maxp[4:6])[0]
        loca = self.tables["loca"]
        if struct.unpack(">h", head[50:52])[0]:
            self.loca = struct.unpack(f">{self.count + 1}L", loca)
        else:
            self.loca = [2 * one for one in struct.unpack(f">{self.count + 1}H", loca)]
        long = struct.unpack(">H", self.tables["hhea"][34:36])[0]
        hmtx = self.tables["hmtx"]
        self.wide = [struct.unpack(">H", hmtx[4 * min(at, long - 1):4 * min(at, long - 1) + 2])[0] for at in range(self.count)]
        sides = [hmtx[4 * at + 2:4 * at + 4] if at < long else hmtx[2 * long + 2 * at:2 * long + 2 * at + 2]
                 for at in range(self.count)]
        self.metrics = [struct.pack(">H", wide) + side for wide, side in zip(self.wide, sides)]
        self.cmap = self.read_cmap()

    def read_cmap(self):
        data = self.tables["cmap"]
        best = {}
        for at in range(struct.unpack(">H", data[2:4])[0]):
            platform, encoding, offset = struct.unpack(">HHL", data[4 + 8 * at:12 + 8 * at])
            kind = struct.unpack(">H", data[offset:offset + 2])[0]
            if (platform, encoding) not in ((3, 1), (3, 10), (0, 3), (0, 4)):
                continue
            if kind == 4:
                best.update({code: glyph for code, glyph in self.format4(data[offset:]) if code not in best})
            elif kind == 12:
                for group in range(struct.unpack(">L", data[offset + 12:offset + 16])[0]):
                    first, last, glyph = struct.unpack(">LLL", data[offset + 16 + 12 * group:offset + 28 + 12 * group])
                    best.update({first + step: glyph + step for step in range(last - first + 1)})
        return best

    @staticmethod
    def format4(data):
        half = struct.unpack(">H", data[6:8])[0] // 2
        read = lambda at, kind="H": struct.unpack(f">{half}{kind}", data[at:at + 2 * half])
        ends, starts = read(14), read(16 + 2 * half)
        deltas, offsets = read(16 + 4 * half, "h"), read(16 + 6 * half)
        for at in range(half):
            for code in range(starts[at], ends[at] + 1):
                if code == 0xFFFF:
                    continue
                if offsets[at]:
                    place = 16 + 6 * half + 2 * at + offsets[at] + 2 * (code - starts[at])
                    glyph = struct.unpack(">H", data[place:place + 2])[0]
                    glyph = (glyph + deltas[at]) & 0xFFFF if glyph else 0
                else:
                    glyph = (code + deltas[at]) & 0xFFFF
                if glyph:
                    yield code, glyph

    def raw(self, glyph):
        return self.tables["glyf"][self.loca[glyph]:self.loca[glyph + 1]]

    def outline(self, glyph, deep=0):
        """Its contours, each a list of (x, y, on the curve)"""
        data = self.raw(glyph)
        if not data:
            return []
        if deep > 6:
            raise ValueError("a glyph that is made of itself")
        count = struct.unpack(">h", data[:2])[0]
        return self.simple(data, count) if count >= 0 else self.compound(data, deep)

    @staticmethod
    def simple(data, count):
        ends = struct.unpack(f">{count}H", data[10:10 + 2 * count])
        points = ends[-1] + 1 if count else 0
        at = 10 + 2 * count
        at += 2 + struct.unpack(">H", data[at:at + 2])[0]
        flags = []
        while len(flags) < points:
            flag = data[at]
            at += 1
            flags.append(flag)
            if flag & 8:
                flags += [flag] * data[at]
                at += 1
        axes = []
        for short, same in ((2, 16), (4, 32)):
            value, values = 0, []
            for flag in flags:
                if flag & short:
                    value += data[at] if flag & same else -data[at]
                    at += 1
                elif not flag & same:
                    value += struct.unpack(">h", data[at:at + 2])[0]
                    at += 2
                values.append(value)
            axes.append(values)
        all_points = [(x, y, bool(flag & 1)) for x, y, flag in zip(*axes, flags)]
        return [all_points[start:end + 1] for start, end in zip([0, *(one + 1 for one in ends[:-1])], ends)]

    @staticmethod
    def parts(data):
        """Of a glyph that is made of others: where each one goes, how it is turned, and which it is"""
        out, at = [], 10
        while True:
            flags, glyph = struct.unpack(">HH", data[at:at + 4])
            at += 4
            if not flags & 2:
                raise ValueError("a part of a glyph that is placed by one of its points")
            dx, dy = struct.unpack(">hh" if flags & 1 else ">bb", data[at:at + (4 if flags & 1 else 2)])
            at += 4 if flags & 1 else 2
            number = 1 if flags & 8 else 2 if flags & 64 else 4 if flags & 128 else 0
            given = [one / 16384 for one in struct.unpack(f">{number}h", data[at:at + 2 * number])]
            at += 2 * number
            a, b, c, d = {0: (1, 0, 0, 1), 1: (*given, 0, 0, *given), 2: (*given[:1], 0, 0, *given[1:]), 4: given}[number]
            out.append((dx, dy, (a, b, c, d), glyph))
            if not flags & 32:
                return out

    def compound(self, data, deep):
        return [[(a * x + c * y + dx, b * x + d * y + dy, on) for x, y, on in contour]
                for dx, dy, (a, b, c, d), glyph in self.parts(data) for contour in self.outline(glyph, deep + 1)]


class Weight:
    """The outlines of a variable font at one weight: https://learn.microsoft.com/typography/opentype/spec/gvar"""

    def __init__(self, font, weight):
        self.font = font
        fvar, avar, gvar = (font.tables[tag] for tag in ("fvar", "avar", "gvar"))
        axes, _, count = struct.unpack(">HHH", fvar[4:10])
        tag, least, usual, most = struct.unpack(">4slll", fvar[axes:axes + 16])
        if count != 1 or tag != b"wght" or not least <= weight * 65536 <= most:
            raise ValueError("a font that varies in something else")
        way = weight * 65536 - usual
        place = way / (most - usual) if way > 0 else way / (usual - least) if way else 0
        pairs = [[one / 16384 for one in struct.unpack(">hh", avar[10 + 4 * at:14 + 4 * at])]
                 for at in range(struct.unpack(">H", avar[8:10])[0])]
        for (a, b), (c, d) in zip(pairs, pairs[1:]):
            if a <= place <= c:
                place = b + (place - a) * (d - b) / (c - a)
                break
        self.place = place
        _, _, axes, shared, shared_at, count, flags, self.at = struct.unpack(">HHHHLHHL", gvar[:20])
        self.shared = [struct.unpack(">h", gvar[shared_at + 2 * at:shared_at + 2 * at + 2])[0] / 16384 for at in range(shared)]
        self.offsets = struct.unpack(f">{count + 1}L", gvar[20:24 + 4 * count]) if flags & 1 else \
            [2 * one for one in struct.unpack(f">{count + 1}H", gvar[20:22 + 2 * count])]
        self.gvar, self.wider = gvar, self.widths(font.tables["HVAR"], font.count)

    def widths(self, data, count):
        """How much wider each glyph is: https://learn.microsoft.com/typography/opentype/spec/hvar"""
        store, mapped = struct.unpack(">LL", data[4:12])
        regions, parts = struct.unpack(">LH", data[store + 2:store + 8])
        form, entry, last = struct.unpack(">BBH", data[mapped:mapped + 4])
        size, low = (entry >> 4 & 3) + 1, (entry & 15) + 1
        if not mapped or form:
            raise ValueError("a table of widths of another form")
        regions += store
        shares = []
        for at in range(struct.unpack(">H", data[regions + 2:regions + 4])[0]):
            start, peak, end = (one / 16384 for one in struct.unpack(">3h", data[regions + 4 + 6 * at:regions + 10 + 6 * at]))
            shares.append(self.share(peak, start, end))
        steps = []
        for part in range(parts):
            at = store + struct.unpack(">L", data[store + 8 + 4 * part:store + 12 + 4 * part])[0]
            items, words, used = struct.unpack(">3H", data[at:at + 6])
            if words & 0x8000:
                raise ValueError("a table of widths of another form")
            used, at = struct.unpack(f">{used}H", data[at + 6:at + 6 + 2 * used]), at + 6 + 2 * used
            kind = f">{words}h{len(used) - words}b"
            wide = struct.calcsize(kind)
            steps.append([sum(shares[region] * step for region, step in
                              zip(used, struct.unpack(kind, data[at + wide * one:at + wide * (one + 1)]))) for one in range(items)])
        out = []
        for glyph in range(count):
            at = mapped + 4 + size * min(glyph, last - 1)
            place = int.from_bytes(data[at:at + size], "big")
            out.append(steps[place >> low][place & (1 << low) - 1])
        return out

    @staticmethod
    def numbers(data, at):
        """The points that a change says, or None for all of them"""
        count = data[at]
        at += 1
        if count & 128:
            count = (count & 127) << 8 | data[at]
            at += 1
        if not count:
            return None, at
        out, last = [], 0
        while len(out) < count:
            run, wide = (data[at] & 127) + 1, data[at] & 128
            at += 1
            for step in struct.unpack(f">{run}{'H' if wide else 'B'}", data[at:at + (2 * run if wide else run)]):
                last += step
                out.append(last)
            at += 2 * run if wide else run
        return out, at

    @staticmethod
    def steps(data, at, count):
        out = []
        while len(out) < count:
            kind, run = data[at] & 192, (data[at] & 63) + 1
            at += 1
            if kind == 128:
                out += [0] * run
                continue
            size = 2 * run if kind == 64 else run
            out += struct.unpack(f">{run}{'h' if kind == 64 else 'b'}", data[at:at + size])
            at += size
        return out, at

    def share(self, peak, start, end):
        """How much of a change is in this weight"""
        place = self.place
        if peak == 0 or place == peak:
            return 1
        if place <= start or place >= end:
            return 0
        return (place - start) / (peak - start) if place < peak else (end - place) / (end - peak)

    def moves(self, glyph, points, ends):
        """How far each of these points goes, and the four after them that say where the glyph starts and ends"""
        total = [[0, 0] for _ in range(len(points) + 4)]
        data = self.gvar[self.at + self.offsets[glyph]:self.at + self.offsets[glyph + 1]]
        if not data:
            return total
        count, body = struct.unpack(">HH", data[:4])
        head, shared = 4, None
        if count & 0x8000:
            shared, body = self.numbers(data, body)
        for _ in range(count & 0xFFF):
            size, index = struct.unpack(">HH", data[head:head + 4])
            head += 4
            if index & 0x8000:
                peak = struct.unpack(">h", data[head:head + 2])[0] / 16384
                head += 2
            else:
                peak = self.shared[index & 0xFFF]
            start, end = min(peak, 0), max(peak, 0)
            if index & 0x4000:
                start, end = (one / 16384 for one in struct.unpack(">hh", data[head:head + 4]))
                head += 4
            share, at = self.share(peak, start, end), body
            body += size
            said = shared
            if index & 0x2000:
                said, at = self.numbers(data, at)
            all_of_them = said is None
            said = list(range(len(total))) if all_of_them else said
            xs, at = self.steps(data, at, len(said))
            ys, at = self.steps(data, at, len(said))
            if not share:
                continue
            change = {point: (x, y) for point, x, y in zip(said, xs, ys)}
            if ends and not all_of_them:
                self.between(points, ends, change)
            for point, step in change.items():
                for axis in (0, 1):
                    total[point][axis] += share * step[axis]
        return total

    @staticmethod
    def between(points, ends, change):
        """A point of which nothing is said goes with the two of its contour that are at its sides"""
        first = 0
        for last in ends:
            said = [point for point in range(first, last + 1) if point in change]
            made = {}
            for point in range(first, last + 1) if said else ():
                if point in change:
                    continue
                before = max((one for one in said if one < point), default=said[-1])
                after = min((one for one in said if one > point), default=said[0])
                step = []
                for axis in (0, 1):
                    a, b, here = points[before][axis], points[after][axis], points[point][axis]
                    da, db = change[before][axis], change[after][axis]
                    if a > b:
                        a, b, da, db = b, a, db, da
                    if a == b:
                        step.append(da if da == db else 0)
                    elif here <= a or here >= b:
                        step.append(da if here <= a else db)
                    else:
                        step.append(da + (here - a) * (db - da) / (b - a))
                made[point] = step
            change.update(made)
            first = last + 1

    def glyph(self, glyph):
        """Its contours, how wide it is and how far it goes to the left of where it is drawn"""
        data = self.font.raw(glyph)
        wide, side = struct.unpack(">Hh", self.font.metrics[glyph])
        if not data:
            contours, ends, points = [], [], []
        elif struct.unpack(">h", data[:2])[0] >= 0:
            contours = self.font.simple(data, struct.unpack(">h", data[:2])[0])
            points = [point for contour in contours for point in contour]
            ends, last = [], -1
            for contour in contours:
                last += len(contour)
                ends.append(last)
        else:
            points, ends = [part[:2] for part in self.font.parts(data)], []
        moves = self.moves(glyph, points, ends)
        if ends:
            moved = iter([(x + dx, y + dy, on) for (x, y, on), (dx, dy) in zip(points, moves)])
            contours = [[next(moved) for _ in contour] for contour in contours]
        elif points:
            contours = []
            for (dx, dy, turn, part), (mx, my) in zip(self.font.parts(data), moves):
                a, b, c, d = turn
                contours += [[(a * x + c * y + round(dx + mx), b * x + d * y + round(dy + my), on) for x, y, on in contour]
                             for contour in self.glyph(part)[0]]
        contours = [[(round(x), round(y), on) for x, y, on in contour] for contour in contours]
        left = moves[len(points)][0]
        old = struct.unpack(">h", data[2:4])[0] if data else 0
        now = min((x for contour in contours for x, _, _ in contour), default=0)
        return contours, round(wide + self.wider[glyph]), round(side + now - old - left)


def write_glyph(contours):
    if not contours:
        return b""
    points = [(round(x), round(y), on) for contour in contours for x, y, on in contour]
    xs, ys = [one[0] for one in points], [one[1] for one in points]
    out = struct.pack(">hhhhh", len(contours), min(xs), min(ys), max(xs), max(ys))
    end = -1
    for contour in contours:
        end += len(contour)
        out += struct.pack(">H", end)
    out += b"\0\0"
    flags, sides = bytearray(), [bytearray(), bytearray()]
    before = [0, 0]
    for x, y, on in points:
        flag = 1 if on else 0
        for axis, (value, short, same) in enumerate(((x, 2, 16), (y, 4, 32))):
            step = value - before[axis]
            before[axis] = value
            if step == 0:
                flag |= same
            elif abs(step) < 256:
                flag |= short | (same if step > 0 else 0)
                sides[axis].append(abs(step))
            else:
                sides[axis] += struct.pack(">h", step)
        flags.append(flag)
    packed, at = bytearray(), 0
    while at < len(flags):
        run = 1
        while at + run < len(flags) and flags[at + run] == flags[at] and run < 256:
            run += 1
        packed += bytes([flags[at] | 8, run - 1]) if run > 2 else bytes(flags[at:at + run])
        at += run
    out += bytes(packed) + bytes(sides[0]) + bytes(sides[1])
    return out + b"\0" * (-len(out) % 4)


def write_cmap(cmap):
    groups = []
    for code in sorted(cmap):
        if groups and groups[-1][1] == code - 1 and groups[-1][2] + code - groups[-1][0] == cmap[code]:
            groups[-1][1] = code
        else:
            groups.append([code, code, cmap[code]])
    body = struct.pack(">HHLLL", 12, 0, 16 + 12 * len(groups), 0, len(groups))
    body += b"".join(struct.pack(">LLL", *group) for group in groups)
    return struct.pack(">HHHHLHHL", 0, 2, 0, 4, 20, 3, 10, 20) + body


def write_name(copyright_line, licence, weight):
    named = NAME if weight == 400 else f"{NAME} {WEIGHTS[weight]}"
    texts = {0: copyright_line, 1: named, 2: "Regular", 3: f"{NAME} {WEIGHTS[weight]}", 4: named, 5: "Version 1.0",
             6: named.replace(NAME, NAME.replace(" ", "")).replace(" ", "-"), 13: licence, 14: "https://openfontlicense.org"}
    records, body = b"", b""
    for number, text in sorted(texts.items()):
        data = text.encode("utf-16-be")
        records += struct.pack(">HHHHHH", 3, 1, 0x409, number, len(data), len(body))
        body += data
    return struct.pack(">HHH", 0, len(texts), 6 + len(records)) + records + body


def checksum(data):
    data += b"\0" * (-len(data) % 4)
    return sum(struct.unpack(f">{len(data) // 4}L", data)) & 0xFFFFFFFF


def write(all_tables):
    count = len(all_tables)
    power = 1
    while power * 2 <= count:
        power *= 2
    out = struct.pack(">LHHHH", 0x00010000, count, power * 16, power.bit_length() - 1, (count - power) * 16)
    offset, body = 12 + 16 * count, b""
    for tag in sorted(all_tables):
        data = all_tables[tag]
        out += struct.pack(">4sLLL", tag.encode(), checksum(data), offset + len(body), len(data))
        body += data + b"\0" * (-len(data) % 4)
    whole = bytearray(out + body)
    at = offset + sum(len(all_tables[tag]) + -len(all_tables[tag]) % 4 for tag in sorted(all_tables) if tag < "head")
    whole[at + 8:at + 12] = struct.pack(">L", (0xB1B0AFBA - checksum(bytes(whole))) & 0xFFFFFFFF)
    return bytes(whole)


def join(first, second, weight=400):
    """The letters of `second` that `first` does not have, after all of its own at that weight"""
    one, other = Font(first), Font(second)
    glyphs = [one.raw(at) for at in range(one.count)]
    metrics = list(one.metrics)
    scale = one.em / other.em * SCALE
    cmap, made = dict(one.cmap), {}
    most_points = most_contours = 0
    if weight != 400:
        of = Weight(one, weight)
        for at in range(one.count):
            contours, wide, left = of.glyph(at)
            glyphs[at], metrics[at] = write_glyph(contours), struct.pack(">Hh", wide, left)
            most_points = max(most_points, sum(map(len, contours)))
            most_contours = max(most_contours, len(contours))
    # (Jost has the letters of Greek that mathematics uses, and none of the others: a word is not written with two fonts)
    greek = {code for code in other.cmap if 0x370 <= code < 0x400}
    for code in sorted(set(other.cmap) - set(one.cmap) | greek):
        glyph = other.cmap[code]
        if glyph not in made:
            contours = [[(x * scale, y * scale, on) for x, y, on in contour] for contour in other.outline(glyph) if contour]
            data = write_glyph(contours)
            left = struct.unpack(">h", data[2:4])[0] if data else 0
            made[glyph] = len(glyphs)
            glyphs.append(data)
            metrics.append(struct.pack(">Hh", round(other.wide[glyph] * scale), left))
            most_points = max(most_points, sum(map(len, contours)))
            most_contours = max(most_contours, len(contours))
        cmap[code] = made[glyph]
    loca, body = [0], b""
    for data in glyphs:
        body += data + b"\0" * (-len(data) % 4)
        loca.append(len(body))
    head, maxp, hhea = (bytearray(one.tables[tag]) for tag in ("head", "maxp", "hhea"))
    head[8:12] = bytes(4)
    head[50:52] = struct.pack(">h", 1)
    maxp[4:6] = struct.pack(">H", len(glyphs))
    for at, most in ((6, most_points), (8, most_contours)):
        maxp[at:at + 2] = struct.pack(">H", max(most, struct.unpack(">H", maxp[at:at + 2])[0]))
    hhea[34:36] = struct.pack(">H", len(glyphs))
    out = {tag: one.tables[tag] for tag in KEEP if tag in one.tables}
    out["OS/2"] = out["OS/2"][:4] + struct.pack(">H", weight) + out["OS/2"][6:]
    out.update({"head": bytes(head), "maxp": bytes(maxp), "hhea": bytes(hhea), "hmtx": b"".join(metrics), "glyf": body,
                "loca": struct.pack(f">{len(loca)}L", *loca), "cmap": write_cmap(cmap),
                "post": struct.pack(">LlhhLLLLL", 0x00030000, 0, *struct.unpack(">hh", one.tables["post"][8:12]), 0, 0, 0, 0, 0),
                "name": write_name("Copyright 2020 The Jost Project Authors (https://github.com/indestructible-type/Jost). "
                                   "Copyright 2015 Google Inc. (Noto Sans)",
                                   "This Font Software is licensed under the SIL Open Font License, Version 1.1.", weight)})
    return write(out)
