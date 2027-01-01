# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""Makes the test patterns of Kodi of LibreELEC Hades (System > Picture calibration > Test patterns): one
Matroska file for each signal, SDR (BT.709), HDR10 (PQ, BT.2020) and Dolby Vision (profile 8.1: the HDR10
pictures with an RPU each), every pattern a chapter of its own, and patterns.json (what each pattern is: its
regions and their codes). And one more of Dolby Vision, "Dolby Vision black": the patterns near black, mastered
for 4000 cd/m2, brighter than the peak any TV declares, so that a TV that maps the picture itself maps them and
applies to them the black adjustment of Hades (videoscreen.hadesdvblackstep, which moves the trim offset of the
metadata; issue #37: a TV applies trims only to a video mastered brighter than its own target). And three for
the trials of a way of sending a signal (CWinSystemGbm::RunDVTrial()): one card in Dolby Vision, in HDR10+, and in
the Dolby Vision of the 3D films (profile 20: IPT-PQ-c2, as profile 5). And three of 3D (3.0; views_3d()): a picture
of its own for each eye, side by side with every pixel of each, side by side at half the width, and top and bottom at
half the height. And two that are black from end to end, in SDR and in HDR10: what plays while a display is measured
with a colour meter, whose colours Kodi draws in place of the picture (windowing/gbm/measure/Picture.h). Runs at
build time on the build host: x265 encodes, the rest is Python of this
directory and of the clips of "Check picture and sound" (hades-check: card.py, hevc.py, mkv.py, dovi.py), standard
library only. Deterministic: the same bytes on every run.

How a pattern stays on the screen: each pattern is one picture, coded alone (an IDR, lossless: every sample
decodes to the very code asked for), shown for an hour; the next picture is the next pattern. While it is
shown the video plays (no pause: no seek bar over it, no screensaver dims it). The chapters start at those
pictures, so the next and previous chapter keys of the player and its chapter list move between patterns. A
copy of the last picture closes the file an hour after the last chapter starts, so that it is shown as long
as the others.

usage: gen_patterns.py --clips <hades-check clips dir> --x265 <x265> --out <dir> [--only <id,...>]
"""
import argparse
import collections
import hashlib
import json
import math
import os
import subprocess
import sys
import tempfile

HOLD_MS = 3600 * 1000  # how long each pattern is shown
FPS = (24000, 1001)
# x265: every picture an IDR, lossless (the bypass of transform and quantisation: every sample decodes to
# its code by construction, as the SDR card of "Check picture and sound"), and the determinism of gen_video.py
# (one frame thread, a fixed pool, no lookahead slices, no version SEI, C code only)
X265_COMMON = ["--preset", "medium", "--lossless", "--keyint", "1", "--min-keyint", "1", "--bframes", "0",
               "--no-scenecut", "--no-open-gop", "--frame-threads", "1", "--pools", "4",
               "--lookahead-slices", "0", "--no-info", "--sar", "1:1", "--no-asm", "--log-level", "error"]

# the peak of the mastering display of "Dolby Vision black", brighter than any TV declares (cd/m2)
BLACK_MASTER_NITS = 4000.0

FORMATS = [
    {"id": "sdr", "label": "SDR (BT.709)", "file": "hades-patterns-sdr.mkv", "width": 1920, "height": 1080,
     "bits": 8, "signal": "sdr", "matrix": 1, "transfer": 1, "primaries": 1},
    {"id": "hdr10", "label": "HDR10 (PQ, BT.2020)", "file": "hades-patterns-hdr10.mkv", "width": 3840,
     "height": 2160, "bits": 10, "signal": "pq", "matrix": 9, "transfer": 16, "primaries": 9},
    {"id": "dv81", "label": "Dolby Vision (profile 8.1)", "file": "hades-patterns-dv81.mkv", "width": 3840,
     "height": 2160, "bits": 10, "signal": "pq", "matrix": 9, "transfer": 16, "primaries": 9,
     "dovi_profile": 8},
    # (the black adjustment: mastered for 4000 cd/m2, master_nits; the others as card.MASTERING)
    {"id": "dv81black", "label": "Dolby Vision black (profile 8.1, mastered for 4000 cd/m2)",
     "file": "hades-patterns-dv81-black.mkv", "width": 3840, "height": 2160, "bits": 10, "signal": "pq",
     "matrix": 9, "transfer": 16, "primaries": 9, "dovi_profile": 8, "master_nits": BLACK_MASTER_NITS},
    {"id": "converter", "label": "Dolby Vision converter test", "file": "hades-converter-dv81.mkv",
     "width": 3840, "height": 2160, "bits": 10, "signal": "pq", "matrix": 9, "transfer": 16,
     "primaries": 9, "dovi_profile": 8},
    # (the same card in HDR10+: the trial of "HDR10+ over DisplayPort")
    {"id": "hdr10plus", "label": "HDR10+ trial", "file": "hades-trial-hdr10plus.mkv",
     "width": 3840, "height": 2160, "bits": 10, "signal": "pq", "matrix": 9, "transfer": 16,
     "primaries": 9, "hdr10plus": True},
    # (3D: "eye" is the size of the picture of each eye, "views" where the right one starts, "stereo" Matroska's
    # StereoMode: 1 side by side, 3 top and bottom, both with the left eye first)
    {"id": "3dfull", "label": "3D, side by side, whole", "file": "hades-patterns-3d-full.mkv", "width": 3840,
     "height": 1080, "bits": 8, "signal": "sdr", "matrix": 1, "transfer": 1, "primaries": 1,
     "eye": (1920, 1080), "right": (1920, 0), "stereo": 1},
    {"id": "3dsbs", "label": "3D, side by side, half", "file": "hades-patterns-3d-sbs.mkv", "width": 1920,
     "height": 1080, "bits": 8, "signal": "sdr", "matrix": 1, "transfer": 1, "primaries": 1,
     "eye": (960, 1080), "right": (960, 0), "stereo": 1},
    {"id": "3dtab", "label": "3D, top and bottom, half", "file": "hades-patterns-3d-tab.mkv", "width": 1920,
     "height": 1080, "bits": 8, "signal": "sdr", "matrix": 1, "transfer": 1, "primaries": 1,
     "eye": (1920, 540), "right": (0, 540), "stereo": 3},
    # (the same card as profile 20 with compatibility 0 has it, IPT-PQ-c2 of full range: the trial of "3D films in 2D
    # as Dolby Vision". One view: what a player that shows such a film in 2D decodes)
    {"id": "dv20", "label": "Dolby Vision profile 20 trial", "file": "hades-trial-dv20.mkv",
     "width": 3840, "height": 2160, "bits": 10, "signal": "ipt", "matrix": 15, "transfer": 16,
     "primaries": 9, "dovi_profile": 20},
    # (black: under the colours of a measurement with a colour meter. Its light is that of what is drawn over it, a tenth
    # of the screen as bright as the master: by its own it would say that it gives none, which is what 0 means)
    {"id": "metersdr", "label": "Black for a colour meter (SDR)", "file": "hades-meter-sdr.mkv", "width": 1920,
     "height": 1080, "bits": 8, "signal": "sdr", "matrix": 1, "transfer": 1, "primaries": 1},
    {"id": "meterhdr10", "label": "Black for a colour meter (HDR10)", "file": "hades-meter-hdr10.mkv", "width": 3840,
     "height": 2160, "bits": 10, "signal": "pq", "matrix": 9, "transfer": 16, "primaries": 9, "light": (1000, 100)},
]

# grid of 1920x1080 (as card.py): rectangles in grid pixels, multiples of 8, doubled at 3840x2160
GW, GH = 1920, 1080
P3 = ((0.680, 0.320), (0.265, 0.690), (0.150, 0.060))

card = hevc = mkv = dovi = None  # the modules of hades-check (main())


def r8(x):
    return int(math.floor(x / 8.0 + 0.5)) * 8


def centred(area):
    """a window of that fraction of the picture, centred, in the picture's aspect"""
    if area >= 1.0:
        return (0, 0, GW, GH)
    w, h = r8(GW * math.sqrt(area)), r8(GH * math.sqrt(area))
    x, y = r8((GW - w) / 2.0), r8((GH - h) / 2.0)
    return (x, y, x + w, y + h)


def bars(values, bar_w, y0, y1):
    """[(rect, value)] of bars side by side, centred"""
    x = r8((GW - bar_w * len(values)) / 2.0)
    return [((x + k * bar_w, y0, x + (k + 1) * bar_w, y1), v) for k, v in enumerate(values)]


# ----------------------------------------------------------------------------------------------- codes

def grey_sdr(pct):
    """a grey at pct % of the video range, 8 bits (Y = 16 + 2.19 pct)"""
    return card.limited_codes((pct / 100.0, 0.0, 0.0), 8, "grey %r" % pct)


def grey_code(y, bits):
    return (y, 128 << (bits - 8), 128 << (bits - 8))


def colour_sdr(rgbp, what):
    return card.limited_codes(card.ycbcr(rgbp, "bt709"), 8, what)


def grey_pq(nits):
    return card.limited_codes((card.pq_oetf(nits), 0.0, 0.0), 10, "%r cd/m2" % nits)


def colour_pq(rgb_nits, what):
    rgbp = tuple(card.pq_oetf(c) for c in rgb_nits)
    return card.limited_codes(card.ycbcr(rgbp, "bt2020"), 10, what)


def grey_ipt(nits):
    return card.ipt_codes((nits, nits, nits), True, "%r cd/m2" % nits)


def colour_ipt(rgb_nits, what):
    return card.ipt_codes(rgb_nits, False, what)


P3_TO_2020 = None


def p3_in_2020(rgb):
    return tuple(max(c, 0.0) for c in card.apply3(P3_TO_2020, rgb))


def fmt_nits(n):
    return ("%g" % n).replace("e+", "e")


# ------------------------------------------------------------------------------------------- patterns

def converter_card(grey=None, colour=None):
    """Leave the middle free for the confirmation dialog. Both sides carry the same references
    in the video itself so the user can tell a swapped channel from a tinted overlay. Its codes come from
    grey(cd/m2) and colour(BT.2020 light, what it is): those of PQ without them."""
    grey, colour = grey or grey_pq, colour or colour_pq
    ink = grey(100)
    rects = []
    for x in (104, 1560):
        for i, (name, rgb) in enumerate(card.COLOURS[:3]):
            y = 176 + i * 248
            light = card.apply3(card.BT709_TO_BT2020, tuple(100 * c for c in rgb))
            rects.append(((x, y, x + 256, y + 144), colour(light, name)))
            dots = card.label_dots(name.upper())
            dx = x + r8((256 - (len(name) * card.ADVANCE - 1) * card.DOT) / 2) - card.LABEL_X
            dy = y + 160 - card.LABEL_Y
            rects.extend(((a + dx, b + dy, c + dx, d + dy), ink) for a, b, c, d in dots)
    for y in (80, 936):
        rects.extend(bars([grey(v) for v in (0, 1, 5, 15, 30, 50, 75, 100)], 128, y, y + 64))
    for x in (64, 1840):
        for y in (64, 912):
            rects.append(((x, y, x + 16, y + 104), ink))
            a, b = (x, x + 104) if x == 64 else (x - 88, x + 16)
            edge = y if y == 64 else y + 88
            rects.append(((a, edge, b, edge + 16), ink))
    return [("Red, green and blue on both sides", grey(3), rects)]


def card_ipt():
    """... in IPT-PQ-c2, of full range"""
    return converter_card(grey_ipt, colour_ipt)


METER_HOURS = 6  # longer than any measurement: the program that reads the meter ends before (hades-meter@.service)


def meter_black(black):
    return [("Black for a colour meter, hour %d of %d" % (k + 1, METER_HOURS), black, []) for k in range(METER_HOURS)]


# skin, in % of the BT.709 signal at gamma 2.4: five of our own, from the lightest to the darkest, that every display
# reaches in SDR and in HDR. They are what an eye judges first, and none is a grey nor a pure colour
SKIN = (("very light", (92, 78, 70)), ("light", (84, 66, 56)), ("medium", (72, 52, 41)), ("brown", (52, 35, 27)),
        ("dark", (34, 23, 18)))


def skin(colour, black):
    """a pattern for each: its codes come from colour(R'G'B' of BT.709 from 0 to 1, what it is)"""
    out = []
    for n, rgb in SKIN:
        c = colour(tuple(v / 100.0 for v in rgb), "skin %s" % n)
        out.append(("Skin: %s, BT.709 R %d, G %d, B %d %% (Y %d, Cb %d, Cr %d)" % ((n,) + rgb + c), black,
                    [(centred(0.1), c)]))
    return out


def patterns_sdr():
    """[(name, background codes, [(grid rect, codes)])] of SDR: 8 bits, limited range, BT.709"""
    black = grey_sdr(0)
    out = []
    pl = [((560, 240, 720, 840), grey_code(12, 8)), ((880, 240, 1040, 840), grey_code(20, 8)),
          ((1200, 240, 1360, 840), grey_code(25, 8))]
    out.append(("PLUGE: black Y 16, bars Y 12 (-2 %), 20 (+2 %), 25 (+4 %)", black, pl))
    out.append(("Black clipping: bars Y 8 to 25 on Y 16", black,
                bars([grey_code(y, 8) for y in range(8, 26)], 96, 240, 840)))
    out.append(("White clipping: bars Y 230 to 253", black,
                bars([grey_code(y, 8) for y in range(230, 254)], 80, 240, 840)))
    ramp = bars([grey_code(y, 8) for y in range(16, 236)], 8, 120, 520)
    steps = bars([grey_sdr(p) for p in range(0, 101, 10)], 160, 560, 960)
    out.append(("Grey ramp: Y 16 to 235, and steps of 10 %", black, ramp + steps))
    for p in range(0, 101, 5):
        c = grey_sdr(p)
        out.append(("Window 10 %%: grey %d %% (Y %d)" % (p, c[0]), black, [(centred(0.1), c)]))
    for a in (1, 2, 5, 25, 50, 100):
        c = grey_sdr(100)
        out.append(("Window %d %%: white 100 %% (Y %d)" % (a, c[0]), black, [(centred(a / 100.0), c)]))
    names = (("red", (1, 0, 0)), ("green", (0, 1, 0)), ("blue", (0, 0, 1)), ("cyan", (0, 1, 1)),
             ("magenta", (1, 0, 1)), ("yellow", (1, 1, 0)))
    for level in (100, 75):
        for n, rgb in names:
            c = colour_sdr(tuple(level / 100.0 * v for v in rgb), "%s %d" % (n, level))
            out.append(("Colour %d %%: %s (Y %d, Cb %d, Cr %d)" % (level, n, c[0], c[1], c[2]), black,
                        [(centred(0.1), c)]))
    return out + skin(colour_sdr, black)


HDR_STEPS = (0, 0.1, 0.5, 1, 2, 5, 10, 20, 50, 100, 150, 203, 300, 400, 500, 600, 700, 800, 900, 1000)


def black_hdr():
    """the patterns of black of 10 bits, limited range, PQ: PLUGE and black clipping"""
    black = grey_pq(0)
    pl = [((560, 240, 720, 840), grey_code(46, 10)), ((880, 240, 1040, 840), grey_code(82, 10)),
          ((1200, 240, 1360, 840), grey_code(99, 10))]
    return [("PLUGE: black Y 64, bars Y 46 (-2 %), 82 (+2 %), 99 (+4 %)", black, pl),
            ("Black clipping: bars Y 32 to 100 on Y 64", black,
             bars([grey_code(y, 10) for y in range(32, 101, 4)], 96, 240, 840))]


def patterns_hdr():
    """the same for HDR10 and Dolby Vision: 10 bits, limited range, BT.2020, PQ; nothing above 1000 cd/m2,
    the mastering display of the files (card.MASTERING)"""
    black = grey_pq(0)
    out = black_hdr()
    hi = (600, 650, 700, 750, 800, 850, 900, 950, 1000)
    hv = [grey_pq(n) for n in hi]
    out.append(("Highlight steps: 600 to 1000 cd/m2 (Y %d to %d)" % (hv[0][0], hv[-1][0]), black,
                bars(hv, 200, 240, 840)))
    top = grey_pq(1000)[0]
    # (the ramp: two pixels of the grid, four of 3840, for each code)
    ramp_codes = list(range(64, top + 1))
    x0 = r8((GW - len(ramp_codes) * 2) / 2.0)
    ramp = [((x0 + 2 * k, 120, x0 + 2 * (k + 1), 520), grey_code(y, 10)) for k, y in enumerate(ramp_codes)]
    steps = bars([grey_pq(n) for n in (0, 0.1, 1, 10, 50, 100, 203, 400, 600, 800, 1000)], 160, 560, 960)
    out.append(("Grey ramp: Y 64 to %d (0 to 1000 cd/m2), and steps" % top, black, ramp + steps))
    for n in HDR_STEPS:
        c = grey_pq(n)
        out.append(("Window 10 %%: %s cd/m2 (Y %d)" % (fmt_nits(n), c[0]), black, [(centred(0.1), c)]))
    for a in (1, 2, 5, 25, 50, 100):
        c = grey_pq(1000)
        out.append(("Window %d %%: 1000 cd/m2 (Y %d)" % (a, c[0]), black, [(centred(a / 100.0), c)]))
    names = (("red", (1, 0, 0)), ("green", (0, 1, 0)), ("blue", (0, 0, 1)), ("cyan", (0, 1, 1)),
             ("magenta", (1, 0, 1)), ("yellow", (1, 1, 0)))
    for gamut in ("P3-D65", "BT.2020"):
        for n, rgb in names:
            lin = tuple(100.0 * v for v in rgb)
            if gamut == "P3-D65":
                lin = p3_in_2020(lin)
            c = colour_pq(lin, "%s %s" % (gamut, n))
            out.append(("Colour %s: %s, white 100 cd/m2 (Y %d, Cb %d, Cr %d)" % (gamut, n, c[0], c[1], c[2]),
                        black, [(centred(0.1), c)]))

    def of_709(rgbp, what):
        # (as they are seen in SDR on a display of 100 cd/m2)
        return colour_pq(card.apply3(card.BT709_TO_BT2020, tuple(100.0 * v ** 2.4 for v in rgbp)), what)

    return out + skin(of_709, black)


# the steps near black of "Dolby Vision black", in cd/m2
NEAR_BLACK = (0, 0.005, 0.01, 0.02, 0.05, 0.1, 0.2, 0.5, 1)


def patterns_black():
    """the patterns of "Dolby Vision black" (10 bits, limited range, BT.2020, PQ, mastered for 4000 cd/m2): PLUGE
    and black clipping, the steps near black side by side and apart on black, and the steps again with a highlight
    at the peak of the master (a picture whose own level 1 reaches it)"""
    black = grey_pq(0)
    out = black_hdr()
    nb = [grey_pq(n) for n in NEAR_BLACK]
    what = ", ".join(fmt_nits(n) for n in NEAR_BLACK)
    steps = bars(nb, 200, 240, 840)
    out.append(("Near-black steps: %s cd/m2 (Y %d to %d)" % (what, nb[0][0], nb[-1][0]), black, steps))
    x0 = r8((GW - (8 * 144 + 7 * 64)) / 2.0)
    patches = [((x0 + k * 208, 464, x0 + k * 208 + 144, 608), c) for k, c in enumerate(nb[1:])]
    out.append(("Near-black patches on black: %s cd/m2" % ", ".join(fmt_nits(n) for n in NEAR_BLACK[1:]),
                black, patches))
    # (the highest code at or below the peak of the master: MaxCLL no higher than the mastering display)
    top = int(math.floor(64 + 876 * card.pq_oetf(BLACK_MASTER_NITS)))
    out.append(("Near-black steps with a highlight at the peak of the master (Y %d)" % top, black,
                steps + [((1760, 40, 1880, 120), grey_code(top, 10))]))
    return out


# ------------------------------------------------------------------------------------------------- 3D

# a region of lines instead of one colour: "upright" (columns) or "lying" (rows), n pixels of a and n of b in turn from
# its corner (x0, y0), of the same chroma
Lines = collections.namedtuple("Lines", "way a b n x0 y0")
DIGITS = {"2": ("01110", "10001", "00001", "00110", "01000", "10000", "11111"),
          "4": ("00010", "00110", "01010", "10010", "11111", "00010", "00010")}


def glyphs(text, x, y, dot):
    """the dots of a text from (x, y) on, as rectangles of the grid"""
    out = []
    for n, ch in enumerate(text):
        for row, bits in enumerate(DIGITS.get(ch) or card.FONT[ch]):
            for col, on in enumerate(bits):
                if on == "1":
                    x0, y0 = x + (n * card.ADVANCE + col) * dot, y + row * dot
                    out.append((x0, y0, x0 + dot, y0 + dot))
    return out


def outline(c):
    """a frame on the screen itself, the same for both eyes: what they hold on to"""
    x0, y0, x1, y1, t = 80, 40, 1840, 1040, 8
    return [((x0, y0, x1, y0 + t), c), ((x0, y1 - t, x1, y1), c), ((x0, y0, x0 + t, y1), c), ((x1 - t, y0, x1, y1), c)]


def arrow(left, c):
    """an arrow to the left on the left side with an L under it, or its mirror with an R"""
    rects = [(240 + 8 * i, 440 - 8 * (i + 1), 248 + 8 * i, 440 + 8 * (i + 1)) for i in range(30)]
    rects.append((480, 360, 800, 520))
    if not left:
        rects = [(GW - x1, y0, GW - x0, y1) for x0, y0, x1, y1 in rects]
    return [(r, c) for r in rects + glyphs("L" if left else "R", 520 if left else GW - 640, 744, 24)]


# the light of the patches of "Crosstalk, measured", in % of that of white
LEAKS = (1, 2, 3, 5, 10)
# how far to the right the picture of the left eye is of that of the right one for each box of "Depth", in pixels of a
# picture 1920 wide: less than 0 is behind the screen, more is before it
DISPARITIES = (-16, -8, 0, 8, 16)


def cards_3d():
    """[(name, rects for the left eye, rects for the right eye)] on black, on the grid of one eye (1920x1080)"""
    white, frame = grey_sdr(100), outline(grey_sdr(40))
    out = [("Which eye: arrow to the left and L for the left eye, arrow to the right and R for the right eye",
            frame + arrow(True, white), frame + arrow(False, white))]
    out.append(("Crosstalk by colour: red for the left eye, green for the right eye",
                frame + [(centred(0.25), colour_sdr((1, 0, 0), "red"))],
                frame + [(centred(0.25), colour_sdr((0, 1, 0), "green"))]))

    # white for one eye where the other one has black, with patches of known light beside it for that other eye
    # (the light that they give on a display of gamma 2.4)
    def leak(y):
        patches = [((1032 + 136 * k, y, 1032 + 136 * k + 120, y + 248), grey_sdr(100.0 * (v / 100.0) ** (1 / 2.4)))
                   for k, v in enumerate(LEAKS)]
        for k, v in enumerate(LEAKS):
            wide = (len(str(v)) * card.ADVANCE - 1) * 8
            patches += [(r, white) for r in glyphs(str(v), 1032 + 136 * k + r8((120 - wide) / 2.0), y + 288, 8)]
        return patches

    block = lambda y: [((200, y, 960, y + 360), white)]
    out.append(("Crosstalk, measured: patches of %s and %d %% of the light of white" %
                (", ".join("%d" % v for v in LEAKS[:-1]), LEAKS[-1]),
                frame + block(120) + leak(600), frame + leak(120) + block(600)))
    # (the last column: an even grey of the same light as the lines, which is what lines that are lost look like)
    lines = []
    for k, n in enumerate((1, 2, 4)):
        x = 112 + 448 * k
        lines += [((x, 104, x + 352, 456), Lines("upright", white, grey_sdr(0), n, 0, 0)),
                  ((x, 520, x + 352, 872), Lines("lying", white, grey_sdr(0), n, 0, 0))]
        lines += [(r, white) for r in glyphs(str(n), x + 152, 928, 8)]
    lines.append(((1456, 104, 1808, 872), grey_sdr(100.0 * 0.5 ** (1 / 2.4))))
    out.append(("Resolution of each eye: lines of 1, 2 and 4 pixels, upright and lying, and an even grey of their light",
                frame + lines, frame + lines))
    eyes = ([], [])
    for k, d in enumerate(DISPARITIES):
        for rects, move in zip(eyes, (d // 2, -(d // 2))):
            x = 168 + 336 * k + move
            rects.append(((x, 400, x + 240, 640), grey_sdr(75)))
            rects.extend((r, grey_sdr(0)) for r in glyphs(str(k + 1), x + 64, 440, 24))
    out.append(("Depth: 1 is the farthest, 3 is on the screen, 5 is the nearest", frame + eyes[0], frame + eyes[1]))
    # the black, the white and the greys of the SDR patterns, the same in both eyes: through the glasses 3D is darker
    sdr = patterns_sdr()
    for k in (0, 2, 3):
        out.append(("Both eyes: " + sdr[k][0], sdr[k][2], sdr[k][2]))
    return out


def patterns_3d(f):
    """the cards of 3D as the frame of a format, in its pixels"""
    (ew, eh), out = f["eye"], []
    for name, left, right in cards_3d():
        rects = []
        for view, (dx, dy) in ((left, (0, 0)), (right, f["right"])):
            for (x0, y0, x1, y1), c in view:
                r = (dx + x0 * ew // GW, dy + y0 * eh // GH, dx + x1 * ew // GW, dy + y1 * eh // GH)
                rects.append((r, c._replace(x0=r[0], y0=r[1]) if isinstance(c, Lines) else c))
        out.append((name, grey_sdr(0), rects))
    return out


# --------------------------------------------------------------------------------------------- raster

def scaled(f, rect):
    if "eye" in f:  # (already in its pixels: patterns_3d())
        return rect
    s = f["width"] // GW
    return tuple(v * s for v in rect)


def spans(f, bg, rects):
    """[(y0, y1, [(x0, x1, codes)])]: bands of rows, each as its runs left to right over the whole width"""
    w, h = f["width"], f["height"]
    rs = [(scaled(f, r), c) for r, c in rects]
    ys = sorted({0, h} | {r[1] for r, _ in rs} | {r[3] for r, _ in rs})
    out = []
    for y0, y1 in zip(ys, ys[1:]):
        row = [(0, w, bg)]
        for (x0, ry0, x1, ry1), c in rs:
            if ry0 <= y0 and y1 <= ry1:
                new = []
                for a, b, v in row:
                    if b <= x0 or a >= x1:
                        new.append((a, b, v))
                        continue
                    if a < x0:
                        new.append((a, x0, v))
                    new.append((max(a, x0), min(b, x1), c))
                    if b > x1:
                        new.append((x1, b, v))
                row = new
        out.append((y0, y1, row))
    return out


def planes(f, bg, rects):
    """the picture as three planes of codes (8 bits, or 16-bit little endian), 4:2:0; every edge is even, so
    each chroma sample belongs to one region (of lines, both have the same chroma)"""
    big = f["bits"] > 8

    def run(code, n):
        return (code.to_bytes(2, "little") if big else bytes((code,))) * n

    def luma(v, a, b, y):
        if not isinstance(v, Lines):
            return run(v[0], b - a)
        if v.way == "lying":
            return run((v.a, v.b)[(y - v.y0) // v.n % 2][0], b - a)
        first = (a - v.x0) % (2 * v.n) * (2 if big else 1)
        pair = run(v.a[0], v.n) + run(v.b[0], v.n)
        return (pair * ((b - a) // (2 * v.n) + 2))[first:first + (b - a) * (2 if big else 1)]

    y_plane, cb_plane, cr_plane = [], [], []
    for y0, y1, row in spans(f, bg, rects):
        if y0 % 2 or y1 % 2 or any(a % 2 or b % 2 for a, b, _ in row):
            raise SystemExit("an edge of a pattern is not even")
        if any(isinstance(v, Lines) and v.a[1:] != v.b[1:] for _, _, v in row):
            raise SystemExit("lines of two chromas")
        if any(isinstance(v, Lines) and v.way == "lying" for _, _, v in row):
            y_plane.extend(b"".join(luma(v, a, b, y) for a, b, v in row) for y in range(y0, y1))
        else:
            y_plane.append(b"".join(luma(v, a, b, y0) for a, b, v in row) * (y1 - y0))
        row = [(a, b, v.a if isinstance(v, Lines) else v) for a, b, v in row]
        cb_plane.append(b"".join(run(v[1], (b - a) // 2) for a, b, v in row) * ((y1 - y0) // 2))
        cr_plane.append(b"".join(run(v[2], (b - a) // 2) for a, b, v in row) * ((y1 - y0) // 2))
    return b"".join(y_plane), b"".join(cb_plane), b"".join(cr_plane)


def areas(f, bg, rects):
    """{codes: pixels}"""
    out = {}
    for y0, y1, row in spans(f, bg, rects):
        for a, b, v in row:
            out[v] = out.get(v, 0) + (b - a) * (y1 - y0)
    return out


def rgbp_of(codes, f):
    return card.rgb_from_ycbcr(card.limited_values(codes, f["bits"]), "bt2020")


def light(f, bg, rects):
    """(max component in cd/m2, mean over the picture of each pixel's max component, L1 min, max, mean as
    12-bit PQ codes) of a picture of PQ"""
    ar = areas(f, bg, rects)
    total = float(sum(ar.values()))
    mx_e = {v: min(max(max(rgbp_of(v, f)), 0.0), 1.0) for v in ar}
    mn_e = {v: min(max(min(rgbp_of(v, f)), 0.0), 1.0) for v in ar}
    peak = max(card.pq_eotf(e) for e in mx_e.values())
    mean = sum(card.pq_eotf(mx_e[v]) * n for v, n in ar.items()) / total
    q = lambda e: int(math.floor(e * 4095.0 + 0.5))
    l1 = (q(min(mn_e.values())), q(max(mx_e.values())), q(sum(mx_e[v] * n for v, n in ar.items()) / total))
    return peak, mean, l1


def hdr10plus(f, bg, rects):
    """the HDR10+ metadata of a picture of PQ, as they are coded: {field: value}; one window, no tone curve and
    no target, all measured on the picture. The places of 5 and 10 % of the distribution are those of application
    version 1: a luminance (99.99th percentile), and the percentage of pixels up to 100 cd/m2"""
    pixels = []
    for codes, n in areas(f, bg, rects).items():
        rgb = [card.pq_eotf(min(max(e, 0.0), 1.0)) for e in rgbp_of(codes, f)]
        pixels.append((rgb, 0.2627 * rgb[0] + 0.6780 * rgb[1] + 0.0593 * rgb[2], n))
    total = float(sum(n for _, _, n in pixels))
    coded = lambda nits: int(math.floor(nits * 10.0 + 0.5))  # 1/100000 of 10000 cd/m2

    def at(key, q):
        seen = 0
        for v, n in sorted((key(p), p[2]) for p in pixels):
            seen += n
            if seen >= q * total:
                return coded(v)

    most, luma = (lambda p: max(p[0])), (lambda p: p[1])
    spread = {p: at(most, (99.98 if p == 99 else p) / 100.0) for p in (1, 5, 10, 25, 50, 75, 90, 95, 99)}
    spread[5] = at(luma, 0.9999)
    spread[10] = int(100.0 * sum(p[2] for p in pixels if luma(p) <= 100.0) / total + 0.5)
    return {"maxscl": [coded(max(p[0][c] for p in pixels)) for c in range(3)],
            "average_maxrgb": coded(sum(most(p) * p[2] for p in pixels) / total),
            "distribution": [[p, spread[p]] for p in sorted(spread)]}


def hdr10plus_nal(m):
    """... as an HEVC prefix SEI message (user data registered by ITU-T T.35, SMPTE ST 2094-40 with application
    identifier 4 and version 1; the syntax as FFmpeg's libavutil/hdr_dynamic_metadata.c reads it)"""
    w = dovi.BitWriter()
    for n, v in ((8, 0xB5), (16, 0x003C), (16, 0x0001), (8, 4), (8, 1), (2, 1),
                 (27, 0), (1, 0)):  # one window; no targeted display, no actual peak of one
        w.u(n, v)
    for v in m["maxscl"] + [m["average_maxrgb"]]:
        w.u(17, v)
    w.u(4, len(m["distribution"]))
    for percentage, v in m["distribution"]:
        w.u(7, percentage)
        w.u(17, v)
    w.u(10, 0)  # fraction_bright_pixels
    w.u(3, 0)  # no actual peak of the mastering display, no tone curve, no colour saturation mapping
    w.align()
    data = w.tobytes()
    return bytes([hevc.SEI_PREFIX << 1, 1]) + dovi.emulation_prevent(bytes([4, len(data)]) + data + b"\x80")


# ------------------------------------------------------------------------------------------ the files

def encode(x265, f, pats, path, log, master_display=None, cll=None):
    args = [x265, "--input", "-", "--input-res", "%dx%d" % (f["width"], f["height"]), "--fps", "%d/%d" % FPS,
            "--input-depth", str(f["bits"]), "--output-depth", str(f["bits"]), "--input-csp", "i420",
            "--frames", str(len(pats))] + X265_COMMON
    if f["signal"] == "sdr":
        args += ["--range", "limited", "--colorprim", "bt709", "--transfer", "bt709", "--colormatrix", "bt709"]
    elif f["signal"] == "ipt":
        # (as x265 signals profile 5, and gen_video.py of hades-check: BT.2020, PQ, IPT-C2; no metadata of HDR10,
        # which this picture is not)
        args += ["--range", "full", "--colorprim", "bt2020", "--transfer", "smpte2084", "--colormatrix", "15"]
    else:
        args += ["--range", "limited", "--colorprim", "bt2020", "--transfer", "smpte2084",
                 "--colormatrix", "bt2020nc", "--master-display", master_display, "--max-cll", "%d,%d" % cll]
    args += ["-o", path]
    env = {"LC_ALL": "C", "PATH": os.environ.get("PATH", "/usr/bin:/bin")}
    with open(log, "wb") as err:
        p = subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, stderr=err, env=env)
        try:
            for _, bg, rects in pats:
                p.stdin.write(b"".join(planes(f, bg, rects)))
            p.stdin.close()
        except BrokenPipeError:
            pass
        rc = p.wait()
    if rc:
        with open(log, "rb") as e:
            sys.stderr.write(e.read().decode("utf-8", "replace"))
        raise SystemExit("x265 failed for %s (%d)" % (f["id"], rc))
    return args[1:-2]


CHAPTERS, EDITION, EDITION_UID, EDITION_DEFAULT = 0x1043A770, 0x45B9, 0x45BC, 0x45DB
ATOM, CHAPTER_UID, TIME_START, TIME_END, DISPLAY, CHAP_STRING, CHAP_LANGUAGE = \
    0xB6, 0x73C4, 0x91, 0x92, 0x80, 0x85, 0x437C
DISPLAY_WIDTH, DISPLAY_HEIGHT = 0x54B0, 0x54BA


def write_mkv(path, f, hv, aus, names, colour, mastering, cll, dv):
    """A Matroska file of one HEVC track whose pictures are all key frames, picture k at k x HOLD_MS (one
    cluster each), a copy of the last picture at the end, a chapter for each picture and a cue for each"""
    m = mkv
    num, den = FPS
    frames = len(aus) + 1
    aus = aus + [aus[-1]]
    times = [k * HOLD_MS for k in range(frames)]
    end = times[-1] + (2 * 1000 * den + num) // (2 * num)
    info = m.master(m.INFO, m.uint(m.TIMESTAMP_SCALE, 1000000), m.text(m.MUXING_APP, "LibreELEC Hades patterns"),
                    m.text(m.WRITING_APP, "LibreELEC Hades patterns"), m.flt(m.DURATION, float(end)))
    matrix, rng, transfer, primaries = colour
    col = m.uint(m.MATRIX, matrix) + m.uint(m.RANGE, rng) + m.uint(m.TRANSFER, transfer) + \
        m.uint(m.PRIMARIES, primaries)
    if cll is not None:
        col += m.uint(m.MAX_CLL, cll[0]) + m.uint(m.MAX_FALL, cll[1])
    if mastering is not None:
        prim, white, lmax, lmin = mastering
        xy = [c for p in prim for c in p] + list(white)
        col += m.master(m.MASTERING, *[m.flt(i, v) for i, v in zip(m.MASTERING_IDS, xy)],
                        m.flt(m.LUMINANCE_MAX, lmax), m.flt(m.LUMINANCE_MIN, lmin))
    # (3D: how the two views lie, and the size that each is shown at)
    stereo = [m.uint(m.STEREO_MODE, f["stereo"]), m.uint(DISPLAY_WIDTH, GW), m.uint(DISPLAY_HEIGHT, GH)] \
        if "stereo" in f else []
    video = m.master(m.VIDEO, m.uint(m.PIXEL_WIDTH, f["width"]), m.uint(m.PIXEL_HEIGHT, f["height"]),
                     m.uint(m.FLAG_INTERLACED, 2), *stereo, m.master(m.COLOUR, col))
    entry = [m.uint(m.TRACK_NUMBER, 1), m.uint(m.TRACK_UID, 1), m.uint(m.TRACK_TYPE, 1), m.uint(m.FLAG_LACING, 0),
             m.text(m.LANGUAGE, "und"), m.text(m.CODEC_ID, "V_MPEGH/ISO/HEVC"), m.el(m.CODEC_PRIVATE, hv),
             m.uint(m.DEFAULT_DURATION, (2 * 1000000000 * den + num) // (2 * num))]
    if dv is not None:
        box, record = dv
        entry.append(m.master(m.BLOCK_ADDITION_MAPPING, m.text(m.BLOCK_ADD_ID_NAME, "Dolby Vision configuration"),
                              m.uint(m.BLOCK_ADD_ID_TYPE, int.from_bytes(box, "big")), m.el(m.BLOCK_ADD_ID_EXTRA, record)))
    entry.append(video)
    tracks = m.master(m.TRACKS, m.master(m.TRACK_ENTRY, *entry))
    atoms = []
    for k, name in enumerate(names):
        atoms.append(m.master(ATOM, m.uint(CHAPTER_UID, k + 1), m.uint(TIME_START, times[k] * 1000000),
                              m.uint(TIME_END, times[k + 1] * 1000000),
                              m.master(DISPLAY, m.text(CHAP_STRING, name), m.text(CHAP_LANGUAGE, "eng"))))
    chapters = m.master(CHAPTERS, m.master(EDITION, m.uint(EDITION_UID, 1), m.uint(EDITION_DEFAULT, 1), *atoms))
    clusters = [m.master(m.CLUSTER, m.uint(m.CLUSTER_TIMESTAMP, t),
                         m.el(m.SIMPLE_BLOCK, b"\x81" + b"\x00\x00" + b"\x80" + au)) for t, au in zip(times, aus)]

    def seek(i, pos):
        return m.master(m.SEEK, m.el(m.SEEK_ID, m._id(i)), m.uint(m.SEEK_POSITION, pos, 8))

    def seekhead(pi, pt, pc, pq):
        return m.master(m.SEEKHEAD, seek(m.INFO, pi), seek(m.TRACKS, pt), seek(CHAPTERS, pc), seek(m.CUES, pq))

    pos_info = len(seekhead(0, 0, 0, 0))
    pos_tracks = pos_info + len(info)
    pos_chapters = pos_tracks + len(tracks)
    pos = pos_chapters + len(chapters)
    points = []
    for t, c in zip(times, clusters):
        points.append(m.master(m.CUE_POINT, m.uint(m.CUE_TIME, t),
                               m.master(m.CUE_TRACK_POSITIONS, m.uint(m.CUE_TRACK, 1), m.uint(m.CUE_CLUSTER_POSITION, pos, 8))))
        pos += len(c)
    cues = m.master(m.CUES, *points)
    body = seekhead(pos_info, pos_tracks, pos_chapters, pos) + info + tracks + chapters + b"".join(clusters) + cues
    header = m.master(m.EBML, m.uint(m.EBML_VERSION, 1), m.uint(m.EBML_READ_VERSION, 1), m.uint(m.EBML_MAX_ID, 4),
                      m.uint(m.EBML_MAX_SIZE, 8), m.text(m.DOCTYPE, "matroska"), m.uint(m.DOCTYPE_VERSION, 4),
                      m.uint(m.DOCTYPE_READ_VERSION, 2))
    with open(path, "wb") as out:
        out.write(header + m.el(m.SEGMENT, body, 8))


def mastering_of(f):
    """the mastering display of a format: card.MASTERING (P3-D65, 1000 and 0.005 cd/m2), or its peak master_nits"""
    mm = dict(card.MASTERING)
    if f.get("master_nits"):
        mm["max_nits"] = float(f["master_nits"])
    return mm


def master_display(mm):
    """x265's --master-display of a mastering display (mastering_of()), as gen_video.py writes it"""
    xy = lambda p: "(%d,%d)" % (card.rnd(p[0] / 0.00002, "x"), card.rnd(p[1] / 0.00002, "y"))
    return "G%sB%sR%sWP%sL(%d,%d)" % (xy(P3[1]), xy(P3[2]), xy(P3[0]), xy(card.D65),
                                      card.rnd(mm["max_nits"] * 10000, "Lmax"), card.rnd(mm["min_nits"] * 10000, "Lmin"))


def make(f, pats, x265, out_dir, tmp):
    names = [n for n, _, _ in pats]
    entry = {"file": f["file"], "format": f["id"], "label": f["label"], "width": f["width"],
             "height": f["height"], "bit_depth": f["bits"], "range": "full" if f["signal"] == "ipt" else "limited",
             "fps": list(FPS), "hold_ms": HOLD_MS,
             "colour": {"matrix": f["matrix"], "transfer": f["transfer"], "primaries": f["primaries"]}}
    if "eye" in f:
        (ew, eh), (rx, ry) = f["eye"], f["right"]
        entry["views"] = {"left": [0, 0, ew, eh], "right": [rx, ry, rx + ew, ry + eh]}
    md = cll = mastering = None
    lights = []
    if f["signal"] in ("pq", "ipt"):
        # (of IPT, measured on the same picture coded as HDR10, as level1() of card.py)
        lights = [light(f, bg, rects) for _, bg, rects in (pats if f["signal"] == "pq" else converter_card())]
        cll = f.get("light") or (int(math.floor(max(l[0] for l in lights) + 0.5)),
                                 int(math.floor(max(l[1] for l in lights) + 0.5)))
    if f["signal"] == "pq":
        mm = mastering_of(f)
        md = master_display(mm)
        mastering = (P3, card.D65, mm["max_nits"], mm["min_nits"])
        entry["mastering"] = {"primaries": [list(p) for p in P3], "white": list(card.D65),
                              "max_nits": mm["max_nits"], "min_nits": mm["min_nits"]}
        entry["max_cll"], entry["max_fall"] = cll
    stream = os.path.join(tmp, f["id"] + ".hevc")
    static = cll if f["signal"] == "pq" else None
    entry["x265"] = encode(x265, f, pats, stream, os.path.join(tmp, f["id"] + ".log"), md, static)
    with open(stream, "rb") as fh:
        nals = hevc.split_annexb(fh.read())
    aus = hevc.access_units(nals)
    if len(aus) != len(pats):
        raise SystemExit("%s: %d access units, %d pictures expected" % (f["id"], len(aus), len(pats)))
    if any(hevc.nal_type(n) == hevc.UNSPEC62 for n in nals):
        raise SystemExit("%s: the encoder wrote a NAL unit of type 62" % f["id"])
    hv, sps = hevc.hvcc(nals)
    if (sps["width"], sps["height"], sps["bit_depth_luma"], sps["chroma_format_idc"]) != \
            (f["width"], f["height"], f["bits"], 1):
        raise SystemExit("%s: the stream is not what was asked for: %r" % (f["id"], sps))
    dv = None
    rpus = []
    if f.get("dovi_profile"):
        mm = mastering_of(f)
        level = dovi.dv_level(f["width"], f["height"], FPS)
        # (an RPU of compatibility 0 is that of profile 5, whichever of the two the container says)
        ipt = f["signal"] == "ipt"
        compatibility = 0 if ipt else 1
        for k, (peak, mean, l1) in enumerate(lights):
            # clamped as dovi_tool clamps a level 1 block for CM v2.9 (as card.level1())
            cmx = max(l1[1], 2081)
            cl1 = (min(l1[0], 12), cmx, min(max(l1[2], 819), cmx - 1))
            nal = dovi.rpu_nal(dovi.metadata(5 if ipt else 8, cl1, mm, cll[0], cll[1], True))
            aus[k] = aus[k] + [nal]
            rpus.append({"l1_measured": list(l1), "l1": list(cl1), "bytes": len(nal)})
        # ("dvvC" for profile 20 too: Matroska, and FFmpeg's reader of it, have no name for those above 10)
        dv = (dovi.config_box_type(f["dovi_profile"]), dovi.config_record(f["dovi_profile"], level, compatibility))
        entry["dovi"] = {"profile": f["dovi_profile"], "level": level, "compatibility": compatibility,
                         "config_box": dv[0].decode(),
                         "l6": {"max_luminance": card.rnd(mm["max_nits"], "L6"),
                                "min_luminance": card.rnd(mm["min_nits"] * 10000, "L6"),
                                "max_cll": cll[0], "max_fall": cll[1]}}
    if f.get("hdr10plus"):
        entry["hdr10plus"] = [hdr10plus(f, bg, rects) for _, bg, rects in pats]
        for k, m in enumerate(entry["hdr10plus"]):  # before the first slice of its picture
            first = next(i for i, n in enumerate(aus[k]) if hevc.nal_type(n) < 32)
            aus[k] = aus[k][:first] + [hdr10plus_nal(m)] + aus[k][first:]
    path = os.path.join(out_dir, f["file"])
    write_mkv(path, f, hv, [hevc.length_prefixed(au) for au in aus], names,
              (f["matrix"], 2 if f["signal"] == "ipt" else 1, f["transfer"], f["primaries"]), mastering, static, dv)
    chapters = []
    for k, (name, bg, rects) in enumerate(pats):
        c = {"name": name, "start_ms": k * HOLD_MS, "background": list(bg),
             "regions": [{"rect": list(scaled(f, r)), "codes": list(v.a), "lines": v.way, "other": list(v.b),
                          "pixels": v.n} if isinstance(v, Lines) else {"rect": list(scaled(f, r)), "codes": list(v)}
                         for r, v in rects]}
        if lights:
            c["max_nits"] = round(lights[k][0], 3)
            c["mean_nits"] = round(lights[k][1], 3)
        if rpus:
            c["rpu"] = rpus[k]
        chapters.append(c)
    entry["chapters"] = chapters
    entry["bytes"] = os.path.getsize(path)
    with open(path, "rb") as fh:
        entry["sha256"] = hashlib.sha256(fh.read()).hexdigest()
    return entry


def load_clips(d):
    global card, hevc, mkv, dovi, P3_TO_2020
    sys.path.insert(0, d)
    import card as c, hevc as h, mkv as m, dovi as dv  # noqa: E401
    card, hevc, mkv, dovi = c, h, m, dv
    P3_TO_2020 = card.mul3(card.inverse3(card.npm(card.BT2020, card.D65)), card.npm(P3, card.D65))


def all_patterns(fid):
    for f in FORMATS:
        if f["id"] == fid and "eye" in f:
            return patterns_3d(f)
    return {"sdr": patterns_sdr, "dv81black": patterns_black, "converter": converter_card,
            "hdr10plus": converter_card, "dv20": card_ipt, "metersdr": lambda: meter_black(grey_sdr(0)),
            "meterhdr10": lambda: meter_black(grey_pq(0))}.get(fid, patterns_hdr)()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--clips", required=True)
    ap.add_argument("--x265", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--only", default="")
    a = ap.parse_args()
    load_clips(os.path.abspath(a.clips))
    only = [s for s in a.only.split(",") if s]
    os.makedirs(a.out, exist_ok=True)
    result = {"hold_ms": HOLD_MS, "formats": []}
    with tempfile.TemporaryDirectory(prefix="hades-patterns-") as tmp:
        for f in FORMATS:
            if only and f["id"] not in only:
                continue
            result["formats"].append(make(f, all_patterns(f["id"]), a.x265, a.out, tmp))
    with open(os.path.join(a.out, "patterns.json"), "w", encoding="utf-8") as fh:
        json.dump(result, fh, indent=1, sort_keys=True, ensure_ascii=False)
        fh.write("\n")


if __name__ == "__main__":
    main()
