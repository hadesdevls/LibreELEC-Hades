# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""How long things take to move, for the three ways that the user can choose.

Kodi in LibreELEC Hades changes the times while it runs. Here each time is a constant, and one of three files gives them
when the skin starts: with all of its movement, only with what fades, or with none.
"""
import re
from xml.etree import ElementTree as ET

import rules

LONG = 300  # a delay this long is not movement: it is what is not worth to be shown before
FILES = {"": "Constants_HadesMotion.xml", "soft": "Constants_HadesMotionSoft.xml", "none": "Constants_HadesMotionNone.xml"}
STILL = f"String.IsEmpty(Skin.String({rules.MOTION}))"


class Moves:
    def __init__(self, files):
        self.files = files
        self.times = {}
        for root in files.values():
            for node in root.findall("constant"):
                if node.get("name").startswith("HadesTime"):
                    self.times[node.get("name")] = int(node.text)
        self.constants, self.scrolls = set(), set()

    def number(self, text):
        return self.times[text] if text in self.times else int(text)

    def constant(self, kind, text):
        value = self.number(text)
        if not value:
            return "0"
        self.constants.add((kind, value))
        return f"Hades{kind}{value}"

    def run(self):
        for root in self.files.values():
            for node in root.findall("constant"):
                if node.get("name") in self.times:
                    root.remove(node)
            for node in list(root.iter()):
                if node.tag in ("animation", "effect"):
                    self.animation(node)
                elif node.tag == "fadetime":
                    node.text = self.constant("Fade", node.text.strip())
                for at, child in enumerate(node):
                    if child.tag == "scrolltime":
                        node[at] = self.scroll(child)
        return {name: self.file(motion) for motion, name in FILES.items()}

    def animation(self, node):
        effect = node.get("effect") or (node.get("type") if node.tag == "effect" else None)
        if not effect:
            return
        kind = "Fade" if effect == "fade" else "Move"
        if node.get("time"):
            node.set("time", self.constant(kind, node.get("time")))
        if node.get("delay"):
            node.set("delay", self.constant(kind + "Wait", node.get("delay")))
        if node.get("loop") == "true" or node.get("pulse") == "true":
            if (node.text or "").strip().lower() != "conditional" or not node.get("condition"):
                raise ValueError("something that beats, and not while a condition is true")
            was = node.get("condition")
            node.set("condition", STILL if was == "true" else f"[{was}] + {STILL}")

    def scroll(self, node):
        of = (node.get("tween") or "", node.get("easing") or "", self.number(node.text.strip()))
        self.scrolls.add(of)
        call = ET.Element("include")
        call.text = self.name(of)
        call.tail = node.tail
        return call

    @staticmethod
    def name(of):
        return f"HadesScroll{of[0].capitalize()}{of[1].capitalize()}{of[2]}"

    def file(self, motion):
        root = ET.Element("includes")
        for kind, value in sorted(self.constants):
            still = motion == "none" or motion == "soft" and kind.startswith("Move")
            if still and not (kind.endswith("Wait") and value >= LONG):
                value_now = 0
            else:
                value_now = value
            ET.SubElement(root, "constant", name=f"Hades{kind}{value}").text = str(value_now)
        for of in sorted(self.scrolls):
            node = ET.SubElement(ET.SubElement(root, "include", name=self.name(of)), "scrolltime")
            for key, value in zip(("tween", "easing"), of):
                if value:
                    node.set(key, value)
            node.text = "0" if motion == "none" else str(of[2])
        return root


def calls():
    """What Includes.xml asks for. (The first that says what a name is, is the one that counts)"""
    out = []
    for motion, name in FILES.items():
        node = ET.Element("include", file=name)
        if motion:
            node.set("condition", f"String.IsEqual(Skin.String({rules.MOTION}),{motion})")
        else:
            node.set("condition", "![" + " | ".join(
                f"String.IsEqual(Skin.String({rules.MOTION}),{one})" for one in FILES if one) + "]")
        out.append(node)
    return out
