# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Every colour of the look, wherever the skin writes it, asked of a variable that follows the theme and the tone."""
import copy
import re
from xml.etree import ElementTree as ET

from reduce import INFO, closing, split

PLACES = {"textcolor", "focusedcolor", "disabledcolor", "shadowcolor", "selectedcolor", "invalidcolor", "colordiffuse",
          "headlinecolor", "titlecolor", "backgroundcolor"}
INLINE = re.compile(r"\[COLOR[= ]\s*(\w+)\]")
PARAM = re.compile(r"\$PARAM\[(\w+)\]")
VAR = re.compile(r"\$VAR\[(\w+)\]")
SEVERAL = re.compile(r"\$(INFO|VAR|ESCINFO|ESCVAR)\[")


class Colours:
    def __init__(self, files, tables, looks):
        self.files, self.tables, self.looks = files, tables, looks
        self.asked = {}  # name of the variable: what is written, kind
        self.params, self.variables = set(), set()
        self.made = []  # variables for the words with a colour of their own
        self.left = []

    def tone(self, text, diffuse=False):
        """What to write for a colour, or None if it is not one that follows the look"""
        name = text.strip()
        if diffuse and name.upper() == "FFF7F6F2":
            name = "focus"
        if name in self.tables.named:
            argb, kind = self.tables.named[name]
        elif re.fullmatch(r"[0-9A-Fa-f]{8}", name):
            argb = int(name, 16)
            kind = self.tables.by_value(argb)
            if not kind:
                return None
        else:
            return None
        self.asked[f"HadesTone_{name}"] = (name, argb, kind)
        return f"$VAR[HadesTone_{name}]"

    # where they are: in the places of a colour, in the parameters that end in one, and in the variables that do

    def places(self):
        """Each place of a colour: how to read it, how to write it, the include it is in"""
        for root in self.files.values():
            for top in root:
                inside = top.get("name") if top.tag == "include" else None
                for node in top.iter():
                    if node.tag in PLACES and node.text and len(node) == 0:
                        yield node, None, inside
                    if node.get("colordiffuse"):
                        yield node, "colordiffuse", inside
                    if node.tag == "include" and node.get("content"):
                        for given in node.findall("param"):
                            if (node.get("content"), given.get("name")) in self.params:
                                yield given, "value" if given.get("value") is not None else None, inside
                    if node.tag == "param" and inside and (inside, node.get("name")) in self.params and node in list(top):
                        yield node, "value" if node.get("value") is not None else None, inside
                    if node.tag == "variable" and node.get("name") in self.variables:
                        for value in node.findall("value"):
                            yield value, None, inside

    def follow(self):
        while True:
            before = len(self.params), len(self.variables)
            for node, key, inside in list(self.places()):
                text = (node.text if key is None else node.get(key)) or ""
                match = PARAM.fullmatch(text.strip())
                if match and inside:
                    self.params.add((inside, match[1]))
                match = VAR.fullmatch(text.strip())
                if match:
                    self.variables.add(match[1])
            if before == (len(self.params), len(self.variables)):
                return

    def run(self):
        self.follow()
        for node, key, _ in list(self.places()):
            text = ((node.text if key is None else node.get(key)) or "").strip()
            if text.startswith("="):  # as it is, whatever the look
                new = text[1:]
            else:
                new = self.tone(text, key == "colordiffuse" or node.tag == "colordiffuse")
            if new:
                if key is None:
                    node.text = new
                else:
                    node.set(key, new)
        for name in sorted(self.files):
            for node in list(self.files[name].iter()):
                if node.text and "[COLOR" in node.text:
                    node.text = self.words(node.text, name)
                for key, value in node.attrib.items():
                    if "[COLOR" in value:
                        node.set(key, self.words(value, name))
        return self.variable_nodes()

    # words with a colour of their own

    def inline(self, text):
        def one(match):
            tone = self.tone(match[1])
            return f"[COLOR {tone or match[1]}]"
        return INLINE.sub(one, text)

    def words(self, text, where):
        """[COLOR silver] can be asked of a variable, but not within what $INFO puts before and after: such a piece
        becomes a variable of its own"""
        out, at = "", 0
        while (match := INFO.search(text, at)):
            end = closing(text, match.end() - 1)
            out += self.inline(text[at:match.start()])
            out += self.piece(text[match.start():end + 1], match[1], split(text[match.end():end]), where)
            at = end + 1
        return out + self.inline(text[at:])

    def piece(self, whole, kind, given, where):
        if not any(self.tone(one) for one in INLINE.findall(whole)):
            return whole
        what, before, after = given[0], given[1] if len(given) > 1 else "", ",".join(given[2:])
        if "$PARAM" in whole:  # (a variable has no parameters: the marks before it take the colour of what follows)
            match = re.fullmatch(r"([^\w\[]*)\[COLOR[= ](\w+)\](.*)", before, re.S)
            if not match or after != "[/COLOR]":
                raise ValueError(f"{where}: a colour that cannot follow the look: {whole}")
            return f"[COLOR {self.tone(match[2])}]${kind}[{what},{match[1]}{match[3]},][/COLOR]"
        for name, body in self.made:
            if body.get("made") == whole:
                return f"$VAR[{name}]"
        node = ET.Element("variable", made=whole)
        if "INFO" in kind:
            ET.SubElement(node, "value", condition=f"!String.IsEmpty({what})").text = \
                self.inline(before) + f"${kind}[{what}]" + self.inline(after)
        else:
            self.copy(node, what, self.inline(before), self.inline(after), whole)
            if not len(node):
                return whole
        name = f"HadesWords{len(self.made) + 1}Var"
        node.set("name", name)
        self.made.append((name, node))
        return f"$VAR[{name}]"

    def copy(self, node, of, before, after, whole):
        """The values of another variable with this before and after, where there is something"""
        found = [one for root in self.files.values() for one in root.findall("variable") if one.get("name") == of]
        if len(found) != 1:
            raise ValueError(f"{len(found)} variables are {of}")
        for value in found[0].findall("value"):
            text, condition = value.text or "", value.get("condition")
            pieces, rest, at = [], "", 0
            while (match := SEVERAL.search(text, at)):
                end = closing(text, match.end() - 1)
                rest += text[at:match.start()]
                pieces.append((match[1], split(text[match.end():end])[0]))
                at = end + 1
            rest += text[at:]
            some = None
            if not rest.strip():
                if any("VAR" in kind for kind, _ in pieces):  # what is within others may be nothing: as it was
                    self.left.append(whole)
                    node.clear()
                    return
                some = " | ".join(f"!String.IsEmpty({what})" for _, what in pieces)
            both = [f"[{one}]" for one in (condition, some) if one]
            new = ET.SubElement(node, "value")
            new.text = before + text + after if text.strip() else ""
            if both and text.strip():
                new.set("condition", " + ".join(both) if len(both) > 1 else both[0][1:-1])
            elif condition:
                new.set("condition", condition)
            if some and text.strip():
                stop = ET.SubElement(node, "value")
                if condition:
                    stop.set("condition", condition)

    # what they are

    def variable_nodes(self):
        root = ET.Element("includes")

        def add(name, values):
            node = ET.SubElement(root, "variable", name=name)
            for condition, color in values:
                value = ET.SubElement(node, "value")
                if condition:
                    value.set("condition", condition)
                value.text = color
        tables = self.tables
        for name, (plain, argb, kind) in sorted(self.asked.items()):
            add(name, self.looks.choose(plain, lambda look: f"{look.color(argb, kind):08X}"))
        lit = 'String.StartsWith(Skin.String(hades_ground),drawing)'
        for name, at, less in (("HadesSecondVar", 2, 0xB3), ("HadesLightVar", 1, 0x8C)):
            add(name + "Drawing", self.looks.choose("", lambda look: f"{look.lights(tables)[at] & 0xFFFFFF | less << 24:08X}"))
            add(name + "Whole", self.looks.choose("", lambda look: f"{look.lights(tables)[at]:08X}"))
            add(name, [(lit, f"$VAR[{name}Drawing]"), (None, f"$VAR[{name}Whole]")])
        add("HadesDrawingVar", [(None, "$VAR[HadesLightVarWhole]")])

        def spark(look):
            from look import SHINE, parts
            r, g, b = (min(255, round(v * SHINE)) for v in parts(look.lights(tables)[1]))
            return f"FF{r:02X}{g:02X}{b:02X}"
        add("HadesSparkVar", self.looks.choose("", spark))
        for _, node in self.made:
            node = copy.deepcopy(node)
            del node.attrib["made"]
            root.append(node)
        return root
