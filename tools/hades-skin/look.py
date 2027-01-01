# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The colours and the drawn backgrounds of the Hades look, worked out beforehand.

Kodi in LibreELEC Hades makes them while it runs (guilib/HadesPalette.h and shaders/GLES/2.0/gles_hades_ground.frag). A
skin alone cannot, but the colours that it lets the user choose are five themes and twelve tones: here they become
variables of the skin, one for each colour, and the backgrounds become pictures of light that those colours tint. The
tables are read from the header, and the arithmetic is held to the same cases (tools/regress/kodi-host/look/cases.tsv).
"""
import math
import re

import rules

SHINE = 4.6  # what the first light of the crown takes, at most, of the light of the theme

# table


class Tables:
    def __init__(self, header):
        numbers = r"\{([\d.]+), ([\d.]+)\}"
        chosen = re.search(r"CHOSEN\{\{(.*?)\}\};", header, re.S)[1]
        self.chosen = [(float(a), float(b)) for a, b in re.findall(numbers, chosen)]
        themes = re.search(r"THEMES\{\{(.*?)\}\};", header, re.S)[1]
        self.themes = {name: (float(hue), float(depth), (float(a), float(b)), bool(black)) for name, hue, depth, a, b, black
                       in re.findall(r'\{"(\w+)", ([\d.]+), ([\d.]+), ' + numbers + r"(, true)?\}", themes)}
        tones = re.search(r"TONES\{\{(.*?)\n\}\};", header, re.S)[1]
        self.tones = [(name, int(argb, 16), kind) for name, argb, kind in
                      re.findall(r'\{"(\w*)", 0x([0-9A-F]{8}), Kind::(\w+)\}', tones)]
        if (len(self.chosen), len(self.themes), len(self.tones)) != (12, 5, 50) or len(self.tones) != tones.count("Kind::"):
            raise ValueError("the tables of guilib/HadesPalette.h are not those that this knows how to read")
        self.named = {name: (argb, kind) for name, argb, kind in self.tones if name}

    def by_value(self, argb):
        """A colour that is written by its value and is one of the look, with any alpha"""
        for _, tone, kind in self.tones:
            if kind not in ("FOCUS", "LIGHT") and (tone ^ argb) & 0xFFFFFF == 0:
                return kind
        return None


# arithmetic: guilib/HadesPalette.h, line by line


def gamma(v):
    return 12.92 * v if v <= 0.0031308 else 1.055 * v ** (1 / 2.4) - 0.055


def linear(v):
    return v / 12.92 if v <= 0.04045 else ((v + 0.055) / 1.055) ** 2.4


def linear_of(l, c, h):
    at = h * math.pi / 180
    a, b = c * math.cos(at), c * math.sin(at)
    x = (l + 0.3963377774 * a + 0.2158037573 * b) ** 3
    y = (l - 0.1055613458 * a - 0.0638541728 * b) ** 3
    z = (l - 0.0894841775 * a - 1.2914855480 * b) ** 3
    return (4.0767416621 * x - 3.3077115913 * y + 0.2309699292 * z,
            -1.2684380046 * x + 2.6097574011 * y - 0.3413193965 * z,
            -0.0041960863 * x - 0.7034186147 * y + 1.7076147010 * z)


def shown(l, c, h):
    return all(-0.0001 <= v <= 1.0001 for v in linear_of(l, c, h))


def highest(good, bad, make):
    for _ in range(16):
        middle = (good + bad) / 2
        if shown(*make(middle)):
            good = middle
        else:
            bad = middle
    return good


def argb_of(l, c, h, alpha=0xFF):
    if not shown(l, c, h):
        c = highest(0, c, lambda at: (l, at, h))
    argb = alpha
    for v in linear_of(l, c, h):
        argb = argb << 8 | math.floor(255 * gamma(min(max(v, 0.0), 1.0)) + 0.5)
    return argb


def parts(argb):
    return argb >> 16 & 0xFF, argb >> 8 & 0xFF, argb & 0xFF


def cbrt(v):
    return math.copysign(abs(v) ** (1 / 3), v)


def lightness(argb):
    r, g, b = (linear(v / 255) for v in parts(argb))
    return (0.2104542553 * cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b) +
            0.7936177850 * cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b) -
            0.0040720468 * cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b))


def contrast(one, other):
    def light(argb):
        r, g, b = (linear(v / 255) for v in parts(argb))
        return 0.2126 * r + 0.7152 * g + 0.0722 * b
    a, b = light(one), light(other)
    return (max(a, b) + 0.05) / (min(a, b) + 0.05)


def vivid_of(l, c, h, darkest):
    return l if shown(l, c, h) else highest(darkest, l, lambda at: (at, c, h))


def clamp(v):
    return min(max(v, 0.0), 1.0)


class Look:
    """A theme, and the tone that the user chose, if there is one"""

    def __init__(self, theme, own=None):
        hue, depth, accent, black = theme
        self.own = own is not None
        self.accent = own if self.own else accent
        self.hue, self.depth = (hue, depth) if depth > 0 or not self.own else own
        self.black = black

    def color(self, argb, kind):
        v, s, h = clamp(self.accent[1]), clamp(self.depth), self.accent[0]
        if kind == "WARM" and self.own and self.accent[1] <= 0:
            return argb & 0xFF000000 | 0xF7F6F2
        if kind == "GROUND" and self.black:
            return argb & 0xFF000000
        if (s if kind in ("GROUND", "SURFACE") else v) <= 0:
            return argb
        l, alpha = lightness(argb), argb >> 24
        if kind == "GROUND":
            return argb_of(l + 0.012 * s, 0.020 * s, self.hue, alpha)
        if kind == "SURFACE":
            return argb_of(l + 0.016 * s, 0.032 * s, self.hue, alpha)
        if kind == "TEXT":
            return argb_of(min(1.0, l + 0.025 * v), 0.028 * v, h, alpha)
        if kind == "LIGHT":
            return argb_of(l - 0.075 * v, 0.055 * v, h, alpha)
        if kind == "INK":
            return argb_of(l + 0.02 * v, 0.035 * v, h, alpha)
        if kind == "INK_SOFT":
            return argb_of(l - 0.13 * v ** 1.5, 0.045 * v, h, alpha)
        if kind == "FOCUS":
            c = 0.010 * v + 0.130 * v ** 2.4
            return argb_of(vivid_of(l - 0.115 * v * v, c, h, 0.72), c, h, alpha)
        if kind == "WARM":
            c = 0.155 * v ** 0.9
            return argb_of(vivid_of(l - 0.055 * v, c, h, 0.775), c, h, alpha)
        raise ValueError(f"no such kind of colour: {kind}")

    def lights(self, tables):
        """Where nothing shines, the light of the background, and the other light"""
        plain = self.depth <= 0
        s = 0.35 if plain else clamp(self.depth)
        hue = 262 if plain else self.hue
        other = 62 if plain else hue - 38 if 30 < hue < 125 else hue + 36
        grey, rest = (self.color(*tables.named[name]) for name in ("grey", "rest"))

        def over(top, below):
            a, out = (top >> 24) / 255, 0xFF
            for one, two in zip(parts(top), parts(below)):
                out = out << 8 | math.floor(one * a + two * (1 - a) + 0.5)
            return out

        def readable(l, c, h):
            while l > 0.14 and contrast(grey, over(rest, argb_of(l, c, h))) < 4.5:
                l -= 0.0025
            return argb_of(l, c, h)
        return (self.color(0xFF08080A, "GROUND"), readable(0.32, 0.022 + 0.066 * s, hue),
                readable(0.255, 0.026 + 0.050 * s, other))


class Looks:
    """Every one that can be chosen, and the condition of each"""

    def __init__(self, tables):
        self.tables = tables
        self.all = []
        for theme, of in tables.themes.items():
            chosen = "" if theme == "SKINDEFAULT" else theme
            for at in [None, *range(len(tables.chosen))]:
                tone = "" if at is None else rules.HUES[at]
                if at is not None and tone != "{:g} {:g}".format(tables.chosen[at][0], tables.chosen[at][1] * 100):
                    raise ValueError(f"the tone {at} of rules.py is not that of guilib/HadesPalette.h")
                self.all.append((chosen, tone, Look(of, None if at is None else tables.chosen[at])))

    def choose(self, plain, make):
        """The values of a variable: the look as it comes first, which is what is asked for at every frame by most"""
        found = {(theme, tone): make(look) for theme, tone, look in self.all}
        themes = list(dict.fromkeys(theme for theme, _ in found))
        tones = list(dict.fromkeys(tone for _, tone in found))
        was = found["", ""]
        by_theme = {theme: found[theme, ""] for theme in themes}
        by_tone = {tone: found["", tone] for tone in tones}
        name = {"theme": rules.THEME, "tone": rules.ACCENT}

        def is_one(what, values):
            tests = [f"String.IsEqual(Skin.String({name[what]}),{value})" if value else
                     f"String.IsEmpty(Skin.String({name[what]}))" for value in values]
            return tests[0] if len(tests) == 1 else "[" + " | ".join(tests) + "]"

        def grouped(what, of):
            by = {}
            for value, color in of.items():
                by.setdefault(color, []).append(value)
            return [(is_one(what, values), color) for color, values in by.items()]
        if len(set(found.values())) == 1:
            return [(None, plain)]
        out = [(f"String.IsEmpty(Skin.String({rules.THEME})) + String.IsEmpty(Skin.String({rules.ACCENT}))", was)]
        if all(found[theme, tone] == by_theme[theme] for theme, tone in found):  # of the theme alone
            return [(is_one("theme", [""]), was), *grouped("theme", {k: v for k, v in by_theme.items() if k}), (None, was)]
        if all(found[theme, tone] == by_tone[tone] for theme, tone in found if tone):  # of the tone, if there is one
            return [*out, *grouped("tone", {k: v for k, v in by_tone.items() if k}),
                    *grouped("theme", {k: v for k, v in by_theme.items() if k}), (None, was)]
        for theme in themes:
            of = {tone: found[theme, tone] for tone in tones}
            if len(set(of.values())) == 1:
                out.append((is_one("theme", [theme]), of[""]))
                continue
            out += [(f"{is_one('theme', [theme])} + {test}", color) for test, color in grouped("tone", of)]
        return [*out, (None, was)]
