# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The names of a menu, whole in every language.

Where a name is longer than its place, a label of Kodi in LibreELEC Hades that says <fits> takes smaller letters, or two
lines of them. Kodi as it is published cuts it. It can be told how to write each name, though, by a text of the add-on whose
translation is a number:

    1   as it is
    2   smaller, in the lines that it needs, which are two at most
    3   smaller, in one line that moves while it is chosen: a single word that is longer than its place

The texts of the skin are here to be measured. Those of Kodi come with each language, that is not in its source any more: they
are measured as they were when it left. A name that is not known goes as 2, that is never cut.
"""
import copy
import io
import re
import subprocess
import tarfile
from xml.etree import ElementTree as ET

import words

TRANSLATED = "92d1728346258527e140e9d85dc894a33a5eccd0"  # the last commit of Kodi with its languages in it
ANOTHER = {"no": "nb"}  # how a language was called then
LISTS = (("Home.xml", "9000", (184, 272)), ("SkinSettings.xml", "9000", (414,)), ("SettingsProfile.xml", "9000", (414,)),
         ("Custom_1100_AddonLauncher.xml", "9000", (314,)))  # and how wide the place of its names is: across, and at the side
ROW = 314  # that of a row of the add-ons
LARGE, SMALL = 31, 25
SMALLER = {"HadesMenu": "HadesMenuSmall", "HadesMenuActive": "HadesMenuSmallActive", "HadesTab": "HadesMenuSmall"}
SPARE = 0.97  # of the place: Kodi rounds each letter
ASKED = re.compile(r"\$LOCALIZE\[(\d+)\]")
NOTE = "How a name of a menu is written in this language: tools/hades-skin/names.py"


class Letters:
    """How wide a text is, with the letters of the first font that has them, as Kodi looks for them"""

    def __init__(self, *fonts):
        self.fonts = fonts

    def width(self, text, size):
        total = 0
        for letter in text:
            font = next((one for one in self.fonts if ord(letter) in one.cmap), self.fonts[-1])
            total += font.wide[font.cmap.get(ord(letter), 0)] / font.em
        return total * size

    def goes(self, text, place):
        """The number of it"""
        room = place * SPARE
        if self.width(text, LARGE) <= room:
            return "1"
        rows = [""]
        for word in text.split():
            longer = f"{rows[-1]} {word}".strip()
            if not rows[-1] or self.width(longer, SMALL) <= room:
                rows[-1] = longer
            else:
                rows.append(word)
        return "2" if len(rows) <= 2 and all(self.width(row, SMALL) <= room for row in rows) else "3"


def folder_of(codes, folders):
    """The language of today of each one of then: the one with that name, or the one that is left with its first letters"""
    out = {code: code.lower() for code in codes if code.lower() in folders}
    left = set(folders) - set(out.values())
    for code in codes:
        first = ANOTHER.get(code, code)
        found = [one for one in left if one.split("_")[0] == first]
        if code not in out and len(found) == 1:
            out[code] = found[0]
    return out


def translated(kodi, numbers, folders):
    """language: {number: text}, as Kodi had them"""
    data = subprocess.run(["git", "-C", str(kodi), "archive", TRANSLATED, "language"], capture_output=True, check=True).stdout
    found = {}
    with tarfile.open(fileobj=io.BytesIO(data)) as archive:
        for one in archive:
            if one.name.endswith("/strings.po"):
                text = archive.extractfile(one).read().decode("utf-8")
                texts = {int(at[0]): at[2] for at in re.findall(
                    r'^msgctxt "#(%s)"\nmsgid "(.*)"\nmsgstr "(.*)"$' % "|".join(map(str, sorted(numbers))), text, re.M)}
                found[re.search(r'^"Language: (.+)\\n"$', text, re.M)[1]] = texts
    called = folder_of(found, folders)
    return {called[code]: texts for code, texts in found.items() if code in called}


def in_the_middle(box, high, lines):
    """The box of a name, in the middle of its place of this height, and as high as its whole lines: a name that is not known can
    need more than there are, and Kodi would draw a slice of the next one"""
    now = lines.whole(high, box.findtext("font"))
    top = int(box.findtext("top", "0")) + (high - now) // 2
    for tag in ("top", "bottom", "height"):
        for one in box.findall(tag):
            box.remove(one)
    ET.SubElement(box, "top").text, ET.SubElement(box, "height").text = str(top), str(now)


def written(files, lines):
    """Each label with a name of a menu, in the three ways that it can go. `lines`: lines.Lines. How many there were"""
    count = 0
    rows = [one.text for root in files.values() for one in root.iter("constant") if one.get("name") == "list_item_height"]
    for name, root in files.items():
        for parent in list(root.iter()):
            for node in [one for one in parent if one.tag == "control" and one.find("fits") is not None]:
                said, font = node.findtext("fits").strip(), node.findtext("font").strip()
                row = said == "$PARAM[fits]"
                if node.get("type") != "label" or not row and said != "true" or font not in SMALLER:
                    raise ValueError(f"{name}: a label that has to fit, and is not a name of a menu that is known")
                place = ROW if row else int(node.findtext("width"))
                node.remove(node.find("fits"))
                small = copy.deepcopy(node)
                small.find("font").text = SMALLER[font]
                box = copy.deepcopy(small)
                box.set("type", "textbox")
                for tag in ("scroll", "scrollspeed", "selectedcolor"):
                    for one in box.findall(tag):
                        box.remove(one)
                in_the_middle(box, int(rows[0]) if row else int(node.findtext("height")), lines)
                is_1, is_3 = (f"String.IsEqual(ListItem.Property(name{place}),{number})" for number in (1, 3))
                at = list(parent).index(node)
                for one, when in ((node, is_1), (box, f"![{is_1} | {is_3}]"), (small, is_3)):
                    ET.SubElement(one, "visible").text = f"!$PARAM[fits] | {when}" if row and one is node else when
                if row:  # (the others are only for the lists that ask for it: a list of a thousand films has rows too)
                    only = ET.Element("control", type="group")
                    ET.SubElement(only, "visible").text = "$PARAM[fits]"
                    only.extend((box, small))
                    parent.insert(at + 1, only)
                else:
                    parent.insert(at + 1, box)
                    parent.insert(at + 2, small)
                count += 1
    return count


def fit(files, skin, core, kodi, official, letters, lines):
    """The names of the menus of the skin in the way that fits in each language: `skin` and `core` are the catalogues of Hades,
    and `official` that of Kodi in English; `lines`: lines.Lines. The numbers of the texts that say it"""
    written(files, lines)
    asked = []
    for name, number, places in LISTS:
        menu = next(node for node in files[name].iter("control") if node.get("id") == number and node.get("type") == "list")
        for item in menu.findall("content/item"):
            match = ASKED.fullmatch(item.findtext("label").strip())
            if not match:
                raise ValueError(f"{name}: the menu {number} has a name that is not a text of the catalogues")
            asked += [(item, int(match[1]), place) for place in places]
    theirs = translated(kodi, {text for _, text, _ in asked if text in official}, set(skin))
    free = iter(sorted(set(words.SKIN) - set(skin["en_gb"]), reverse=True))
    numbers = {}
    for item, text, place in asked:
        ways = {}
        for language in skin:
            if text in official:
                known = theirs.get(language, {}).get(text, "") or (official[text][0] if language.startswith("en_") else "")
            else:
                own = skin if text in words.SKIN else core
                english, other = own.get(language, {}).get(text, ("", ""))
                known = other if other and english == own["en_gb"][text][0] else own["en_gb"][text][0]
            ways[language] = letters.goes(known, place) if known else "2"
        if set(ways.values()) == {"1"}:
            value = "$NUMBER[1]"  # (Kodi takes a number that is alone for that of a text)
        else:
            key = tuple(sorted(ways.items()))
            if key not in numbers:
                numbers[key] = next(free)
                for language, way in ways.items():
                    skin[language][numbers[key]] = (ways["en_gb"], way)
            value = f"$LOCALIZE[{numbers[key]}]"
        ET.SubElement(item, "property", name=f"name{place}").text = value
    return set(numbers.values())
