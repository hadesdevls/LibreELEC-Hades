# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Texts that end in a whole line.

In LibreELEC Hades a box of text draws the lines that fit in it, and no part of the next one. Kodi draws a slice of it too.
Here the box is as high as its whole lines, in the place that it had.
"""
import math
import struct
from xml.etree import ElementTree as ET

SPARE = 0.12  # as CGUITextBox of Hades: the last of the height of a line is only for its deepest letters


def tall(letters):
    """How high a line of this font is, of each unit of its size"""
    up, down, gap = struct.unpack(">3h", letters.tables["hhea"][4:10])
    return (up - down + gap) / letters.em


class Lines:
    def __init__(self, fonts, high):
        """fonts: Font.xml; high: of its letters"""
        chosen = next(one for one in fonts.iter("fontset") if one.get("id") == "Default")
        self.line = {one.findtext("name").strip(): round(int(one.findtext("size")) * high) * float(one.findtext("linespacing", "1"))
                     for one in chosen.iter("font")}

    def whole(self, height, font):
        line = self.line[font]
        return min(height, math.ceil(max(1, int(height / line + SPARE)) * line))

    def box(self, node):
        """The parameter that says its height, if it is one"""
        height, font = node.find("height"), node.findtext("font", "").strip()
        given = (height.text or "").strip()
        if given.startswith("$PARAM[") and font in self.line:
            return given[7:-1], font
        if not given.isdigit() or font not in self.line:
            return None  # (a box that grows with its text says how far it goes, in whole lines already)
        now = self.whole(int(given), font)
        height.text = str(now)
        top, less = node.find("top"), int(given) - now
        if top is not None and top.text.strip().isdigit() and node.findtext("aligny") in ("center", "bottom"):
            top.text = str(int(top.text) + (less // 2 if node.findtext("aligny") == "center" else less))
        return None

    def run(self, files):
        """Every box that says wholelines, and those whose height is given to an include"""
        self.files, self.given, self.done = files, [], set()
        for root in files.values():
            for part in ([root] if root.tag == "window" else root.findall("include")):
                found = []
                for node in part.iter("control"):
                    mark = node.find("wholelines")
                    if node.get("type") == "textbox" and mark is not None:
                        node.remove(mark)
                        if given := self.box(node):
                            found.append(given)
                for name, font in dict(found).items():
                    self.parameter(part, name, font, [one for one, _ in found].count(name))
        while self.given:
            self.inside(*self.given.pop())

    def parameter(self, part, name, font, times):
        if ET.tostring(part, "unicode").count(f"$PARAM[{name}]") != times:
            raise ValueError(f"{part.get('name')}: {name} is the height of a text and of something else")
        if (part.get("name"), name) not in self.done:
            self.done.add((part.get("name"), name))
            self.given.append((part.get("name"), name, font))

    def inside(self, include, name, font):
        """What the include has for this parameter, and what each one that asks for it gives"""
        for root in self.files.values():
            for part in ([root] if root.tag == "window" else root.findall("include")):
                for owner in ([part] if part.get("name") == include else []) + [one for one in part.iter("include") if one.get("content") == include]:
                    for param in owner.findall("param"):
                        text = (param.get("value") or param.text or "").strip()
                        if param.get("name") != name:
                            continue
                        if text.isdigit():
                            text = str(self.whole(int(text), font))
                            if param.get("value") is None:
                                param.text = text
                            else:
                                param.set("value", text)
                        elif part.tag == "include" and text.startswith("$PARAM["):
                            # (one that has the include twice, in two places, gives it to both)
                            self.parameter(part, text[7:-1], font, sum((other.get("value") or other.text or "").strip() == text
                                                                       for one in part.iter("include") if one.get("content") == include
                                                                       for other in one.findall(f"param[@name='{name}']")))


def whole(files, fonts, high):
    Lines(fonts, high).run(files)
