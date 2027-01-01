#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Whether everything that a skin asks for is in a Kodi.

    check.py <skin> <kodi> <commit> [<commit> ...]

<skin> is a folder with an addon.xml, <kodi> a repository of its source and each <commit> a Kodi: every condition, label,
order, window, control, tag, text, letter, colour and picture of every window of the skin has to be in it. The windows
are read as Kodi has them, with their includes, whatever the condition of these is: what is only shown at times has to be
right too. Estuary, the skin of that Kodi, is read in the same way first: what it does as well is not said.
"""
import argparse
import re
import sys
import tempfile
from pathlib import Path
from xml.etree import ElementTree as ET

sys.path.insert(0, str(Path(__file__).resolve().parent))
import kodi_words  # noqa: E402
import skin_tree  # noqa: E402
import words  # noqa: E402

CONDITIONS = {"visible", "enable", "usealttexture", "selected"}
LABEL = re.compile(r"\$(INFO|ESCINFO|VAR|ESCVAR|LOCALIZE|NUMBER|ADDON|PARAM|EXP)\[")
NAMES = re.compile(r"\.(Property|Art)\(([^()$]+)\)", re.I)
HEX = re.compile(r"[0-9A-Fa-f]{8}")
COLOURS = {"textcolor", "focusedcolor", "disabledcolor", "selectedcolor", "shadowcolor", "invalidcolor", "colordiffuse",
           "headlinecolor", "titlecolor", "textcolor2", "backgroundcolor", "bordercolor", "color"}
FONTS = {"font", "font2", "monofont", "headingfont"}
FREE = {"control", "onclick"}  # tags whose attributes are read in more ways than one
INNER = ("listitem", "listitemposition", "listitemnowrap", "listitemabsolute")


def closing(text, at):
    depth = 0
    for end in range(at, len(text)):
        depth += (text[end] == "[") - (text[end] == "]")
        if not depth:
            return end
    raise ValueError(f"a bracket that is not closed in {text}")


class Check:
    def __init__(self, folder, kodi, tags=(), answered=None):
        self.folder, self.kodi, self.wrong, self.seen = Path(folder), kodi, {}, set()
        self.skin = skin_tree.Skin(folder, kodi.constant_nodes, kodi.constant_attributes)
        self.known, self.tags = kodi.estuary_names(NAMES), kodi.tags | set(tags)
        self.names, self.set_here, self.asked, self.pictures = {}, set(), set(), {}
        self.answered = answered  # the controls of the windows of Estuary: Kodi answers to them
        self.fonts = [{font.text.strip() for font in one.iter("name")} for one in self.skin.read("Font.xml").iter("fontset")]
        colours = self.folder / "colors/defaults.xml"
        self.colours = {node.get("name") for node in ET.parse(colours).getroot()} if colours.is_file() else set()
        path = self.folder / "language/resource.language.en_gb/strings.po"
        self.texts = words.catalog(path.read_text(encoding="utf-8")) if path.is_file() else {}

    def bad(self, where, what):
        self.wrong.setdefault(what, where)

    # one of each

    def condition(self, text, where):
        if ("condition", text) in self.seen:
            return
        self.seen.add(("condition", text))
        plain = self.skin.expression(text)
        if (found := re.search(r"\$(VAR|INFO|EXP|PARAM)\[", plain)) and found[1] != "INFO":
            self.bad(where, f"a condition with {found[0]}: {text}")
            return
        for match in re.finditer(r"\$INFO\[", plain):  # only the properties and controls of a window take them
            self.label(plain[match.start():closing(plain, match.end() - 1) + 1], where)
        while (match := re.search(r"\$INFO\[", plain)):
            plain = plain[:match.start()] + "1" + plain[closing(plain, match.end() - 1) + 1:]
        self.localize(plain, where)
        for one in self.kodi.condition(plain):
            self.bad(where, f"condition: {one}")
        self.name_of(plain)

    def info(self, text, where):
        try:
            self.kodi.info(text)
        except kodi_words.Unknown as error:
            self.bad(where, f"label: {error}")
        self.name_of(text)

    def name_of(self, text):
        for kind, name in NAMES.findall(text):
            self.names.setdefault((kind.lower(), name.strip().lower()), text)

    def localize(self, text, where):
        for number in re.findall(r"\$LOCALIZE\[(\d*)\]", text):
            self.text(number, where)

    def text(self, number, where):
        if not number.isdigit():
            self.bad(where, f"a text with no number: {number!r}")
        elif 31000 <= int(number) < 32000:
            self.asked.add(int(number))
            if int(number) not in self.texts:
                self.bad(where, f"the text {number} is not in the skin")
        elif int(number) not in self.kodi.strings:
            self.bad(where, f"the text {number} is not in Kodi")

    def label(self, text, where):
        """Everything that is asked for within a text"""
        at = 0
        while (match := LABEL.search(text, at)):
            end = closing(text, match.end() - 1)
            inside, kind, at = text[match.end():end], match[1], end + 1
            if kind in ("INFO", "ESCINFO"):
                parts = kodi_words.split_params(inside) if "," in inside else [inside]
                self.info(parts[0], where)
                for piece in inside[len(parts[0]):].split(","):
                    if "$" in piece:
                        self.label(piece, where)
            elif kind in ("VAR", "ESCVAR"):
                name = inside.split(",")[0].strip()
                if name not in self.skin.variables:
                    self.bad(where, f"the variable {name} is not there")
                elif ("variable", name) not in self.skin.used:
                    self.skin.used.add(("variable", name))
                    self.variable(name)
            elif kind == "LOCALIZE":
                self.text(inside, where)
            elif kind == "ADDON":
                self.bad(where, f"a text of another add-on: {match[0]}{inside}]")
            elif kind in ("PARAM", "EXP"):
                self.bad(where, f"{match[0]}{inside}] is still there")

    def variable(self, name):
        node = self.skin.variable(name)
        where = f"variable {name}"
        for at, value in enumerate(node):
            if value.tag != "value":
                self.bad(where, f"<{value.tag}> in a variable")
            if value.get("condition"):
                self.condition(value.get("condition"), where)
            elif at + 1 < len(node):
                self.bad(where, f"{name}: nothing is read after its value {at + 1}, that has no condition")
            self.label(value.text or "", where)
            self.picture(value.text or "", where)

    def order(self, text, where):
        if text in ("", "-", "noop") or re.fullmatch(r"-?\d+", text) or ("order", text) in self.seen:
            return
        self.seen.add(("order", text))
        self.label(text, where)
        if text.startswith("$VAR[") and closing(text, 4) == len(text) - 1:
            for value in self.skin.variables[text[5:-1]]:
                self.order((value.text or "").strip(), where)
            return
        try:
            name = self.kodi.order(text)
        except kodi_words.Unknown as error:
            self.bad(where, f"order: {error}")
            return
        args = kodi_words.split_params(text[text.index("(") + 1:text.rindex(")")]) if "(" in text else []
        if name == "setproperty":
            self.set_here.add(("property", args[0].lower()))
        for match in re.finditer(r"(\d+)\|", text) if "selectbool" in text.lower() else ():
            self.text(match[1], where)
        if name == "skin.selectbool":
            self.text(args[0], where)

    def picture(self, text, where):
        text = text.strip()
        if re.search(r"\.(png|jpg|gif)$|^special://.*/$", text, re.I) and "$" not in text and "[" not in text:
            self.pictures.setdefault(text, where)

    def colour(self, text, where):
        text = text.strip()
        if text and "$" not in text and not HEX.fullmatch(text) and text not in self.colours:
            self.bad(where, f"the colour {text} is not there")
        self.label(text, where)

    # a window

    def node(self, node, where, kind=""):
        text = (node.text or "").strip()
        if node.tag == "control":
            kind = node.get("type", "")
            if kind not in self.kodi.controls:
                self.bad(where, f"a control {kind}")
        elif node.tag not in self.tags and node.tag not in ("window", "definition"):
            self.bad(where, f"the tag <{node.tag}> of a {kind}")
        for key, value in node.attrib.items():
            if key == "if":
                self.condition(value, where)
            elif key == "condition":
                if value:
                    self.condition(value, where)
            elif key not in self.tags:
                self.bad(where, f"the attribute {key} of <{node.tag}>")
            elif (node.tag, key) in words.PLAIN and value.isdigit():
                self.text(value, where)
            elif key == "colordiffuse":
                self.colour(value, where)
            elif key in ("diffuse", "fallback"):
                self.label(value, where)
                self.picture(value, where)
            else:
                self.label(value, where)
        if node.tag in CONDITIONS:
            if text:
                self.condition(text, where)
        elif re.fullmatch(r"on[a-z]+|altclick", node.tag):
            self.order(text, where)
        elif node.tag == "property":
            self.set_here.add(("property", node.get("name", "").lower()))
            self.label(text, where)
        elif node.tag in COLOURS:
            self.colour(text, where)
        elif node.tag in FONTS:
            for fonts in self.fonts:
                if text and text not in fonts:
                    self.bad(where, f"the font {text} is not there")
        elif node.tag in ("info", "info2") and text and "$" not in text and not text.isdigit():
            self.info(text, where)
        elif node.tag in ("label", "label2", "altlabel", "hinttext") and text.isdigit():
            self.text(text, where)
        elif node.tag in ("animation", "effect"):
            effect = node.get("effect") or (node.get("type") if node.tag == "effect" else "")
            if effect and effect not in self.kodi.effects:
                self.bad(where, f"the animation {effect}")
        elif text:
            self.label(text, where)
        self.picture(text, where)
        for child in node:
            self.node(child, where, kind)

    def navigation(self, root, name):
        """The controls that others lead to are in the window"""
        ids = {node.get("id") for node in root.iter("control")}
        for node in root.iter():
            if node.tag in ("onup", "ondown", "onleft", "onright", "onback", "defaultcontrol", "pagecontrol") or \
                    node.tag in ("onclick", "onfocus") and (node.text or "").lower().startswith("setfocus("):
                text = (node.text or "").strip()
                match = re.match(r"(?:SetFocus|Control\.SetFocus)\((\d+)|(\d+)$", text, re.I)
                number = match and (match[1] or match[2])
                if number and number != "0" and number not in ids:
                    self.bad(name, f"{name}: {node.tag} leads to the control {number}, that is not there")

    def run(self):
        self.files()
        for name in self.skin.windows():
            root = self.skin.window(name)
            self.node(root, name)
            self.navigation(root, name)
        for name, condition in self.skin.conditions_of_files:
            if condition:
                self.condition(condition, name)
        timers = self.skin.xml / "Timers.xml"
        if timers.is_file():
            for node in self.skin.read("Timers.xml").iter():
                if node.tag in ("start", "stop", "reset"):
                    self.condition((node.text or "").strip(), "Timers.xml")
                elif node.tag in ("onstart", "onstop"):
                    self.order((node.text or "").strip(), "Timers.xml")
        for one in self.skin.wrong:
            self.bad("includes", one)
        self.cards()
        self.buttons()
        self.ways()
        self.cycles()
        self.assets()
        for (kind, name), where in self.names.items():
            plain = re.sub(r"\d+", "#", name)
            if (kind, plain) not in self.known and name not in self.kodi.words and (kind, name) not in self.set_here:
                self.bad(where, f"nobody sets the {kind} {name}")
        for path in sorted(self.folder.glob("language/*/strings.po")):  # that is the system, and this is only its skin
            if self.answered is not None and "LibreELEC Hades" in re.sub(r"^#.*$", "", path.read_text(encoding="utf-8"), flags=re.M):
                self.bad(path.parent.name, "a text says LibreELEC Hades")
        for number in sorted(set(self.texts) - self.asked):
            self.bad("strings.po", f"nothing asks for the text {number}")
        for kind, table in (("variable", self.skin.variables), ("include", self.skin.includes),
                            ("expression", self.skin.expressions)):
            for name in table:
                if (kind, name) not in self.skin.used:
                    self.bad(self.skin.where.get((kind, name), "includes"), f"nothing asks for the {kind} {name}")
        return self.wrong

    def buttons(self):
        """A button that does nothing by itself is one that Kodi answers to: Estuary has it too, in the same window"""
        kinds = {"button", "radiobutton", "togglebutton", "slider", "sliderex", "spincontrol", "spincontrolex", "edit", "colorbutton"}
        for name in self.skin.windows() if self.answered is not None else ():
            known = self.answered.get(name, ())
            for control in self.skin.window(name).iter("control"):
                if control.get("type") in kinds and control.get("id") not in known and (
                        not any(control.find(tag) is not None for tag in ("onclick", "onfocus", "action", "info"))
                        and (control.findtext("enable") or "").strip() != "false"):
                    self.bad(name, f"the button {control.get('id')} does nothing")

    def ways(self):
        """Kodi goes from one to the next in a list of controls by what the list gives to its own ones: what is in a group of
        it is told nothing, and a list of titles there keeps the key for itself"""
        for name in self.skin.windows():
            for node in self.skin.window(name).iter("control"):
                if node.get("type") != "grouplist":
                    continue
                down = (node.findtext("orientation") or "vertical").strip() == "vertical"
                for one in (one for group in node.findall("control[@type='group']") for one in group.iter("control")):
                    told = {tag.tag for tag in one if tag.tag.startswith("on")}  # (one that is told nothing is only to be read)
                    if one.get("type") in ("panel", "list", "wraplist", "fixedlist") and told and not told & (
                            {"onup", "ondown"} if down else {"onleft", "onright"}):
                        self.bad(name, f"the list {one.get('id')} cannot be left: it is in a group of a list of controls")

    def cards(self):
        """What a card of the settings says that there is in its page, by the names of the categories of Kodi"""
        said = 0
        for item in self.skin.window("Settings.xml").iter("item"):
            page = re.fullmatch(r"ActivateWindow\((\w+)Settings\)", (item.findtext("onclick") or "").strip())
            if page:
                names = self.kodi.pages.get({"service": "services", "game": "games"}.get(page[1].lower(), page[1].lower()), set())
                for number in re.findall(r"\$LOCALIZE\[(\d+)\]", item.findtext("label2") or ""):
                    said += 1
                    if int(number) not in names:
                        self.bad("Settings.xml", f"{page[0]} has no category {number}")
        if not said:
            self.bad("Settings.xml", "no card says what is in its page")

    def cycles(self):
        """A variable that asks for itself: Kodi ends"""
        asks = {name: set(re.findall(r"\$(?:ESC)?VAR\[([^\],]+)", self.skin.expression(ET.tostring(node, "unicode"))))
                for name, node in self.skin.variables.items()}
        done = set()

        def follow(name, path):
            if name in path:
                self.bad(name, "variables that ask for themselves: " + " > ".join((*path[path.index(name):], name)))
            elif name not in done and name in asks:
                for other in sorted(asks[name]):
                    follow(other, (*path, name))
                done.add(name)
        for name in asks:
            follow(name, ())

    def files(self):
        """The windows that Kodi opens are there, and there is none that nothing opens"""
        here = {path.name for path in self.skin.xml.glob("*.xml")}
        for name in sorted(self.kodi.windows_files - here):
            self.bad("xml", f"the window {name} is not there")
        for name in sorted(here - set(self.skin.loaded) - self.kodi.files - {"Font.xml", "Timers.xml"}):
            if not name.startswith("Custom_"):
                self.bad("xml", f"nothing opens {name}")

    def assets(self):
        media = {path.relative_to(self.folder / "media").as_posix() for path in (self.folder / "media").rglob("*")
                 if path.is_file()}
        for name, where in self.pictures.items():
            if name.startswith("special://skin/"):
                if not (self.folder / name[15:]).exists():
                    self.bad(where, f"the picture {name} is not there")
            elif name.startswith("special://xbmc/"):
                if not self.kodi.has(name[15:], anything=True):
                    self.bad(where, f"the picture {name} is not in Kodi")
            elif "://" not in name and name not in media:
                self.bad(where, f"the picture {name} is not there")
        for node in self.skin.read("Font.xml").iter("font"):
            for one in node:
                if one.tag not in self.kodi.font_tags:
                    self.bad("Font.xml", f"the tag <{one.tag}> of a font")
            for style in set(node.findtext("style", "").split()) - self.kodi.font_styles:
                self.bad("Font.xml", f"the style {style} of a font")
            name = node.findtext("filename").strip()
            if not (self.folder / "fonts" / name).is_file() and not self.kodi.has(f"media/Fonts/{name}", anything=True):
                self.bad("Font.xml", f"the letters {name} are not there")


class Estuary:
    """The skin of a Kodi, as what the others are read against"""
    def __init__(self, kodi):
        with tempfile.TemporaryDirectory() as folder:
            estuary = kodi.estuary(folder)
            self.tags = {word for path in (estuary / "xml").glob("*.xml") for node in ET.parse(path).getroot().iter()
                         for word in (node.tag, *node.attrib) if isinstance(word, str)}
            its = Check(estuary, kodi, self.tags)
            self.wrong = set(its.run())
            self.answered = {name: its.skin.ids(name) for name in its.skin.windows()}
        self.kodi = kodi

    def judge(self, folder):
        """What is wrong in a skin, and where, but for what is wrong in Estuary too"""
        found = Check(folder, self.kodi, self.tags, self.answered).run()
        return {what: where for what, where in found.items() if what not in self.wrong}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("skin", type=Path)
    parser.add_argument("kodi", type=Path)
    parser.add_argument("commit", nargs="+")
    args = parser.parse_args()
    failed = 0
    for commit in args.commit:
        kodi = kodi_words.Kodi(args.kodi, commit)
        wrong = Estuary(kodi).judge(args.skin)
        for what, where in sorted(wrong.items(), key=lambda one: (one[1], one[0])):
            print(f"{commit[:10]} {where}: {what}")
        for head, now in kodi.remembered.items():
            if kodi_words.READ[head] != now:
                print(f"{commit[:10]} the source of Kodi: {head} is not the one that kodi_words.py repeats ({now})")
                failed += 1
        failed += len(wrong)
        print(f"HADES-SKIN {'FAILED' if wrong else 'PASSED'} | Kodi {commit[:10]}: {len(wrong)} wrong")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
