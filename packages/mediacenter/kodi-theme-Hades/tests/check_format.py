# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""The format in the corner of the pictures of videos: what each title says there, and where, with the faults that change it.
The conditions and the labels of the skin are answered here, with what Kodi would know of each title."""

import re
from xml.etree import ElementTree as ET

KINDS = ("wide", "poster", "square", "photo", "banner")
SETTING = "Skin.HasSetting(hades_card_format)"


def check(ok, detail):
    if not ok:
        raise AssertionError(detail)


class Title:
    """What Kodi answers of a title: `facts` are its labels and the conditions that are true of it"""

    def __init__(self, sheets, facts):
        self.facts = facts
        self.expressions = {e.get("name"): "[" + e.text.strip() + "]" for sheet in sheets for e in sheet.findall("expression")}
        self.variables = {v.get("name"): v.findall("value") for sheet in sheets for v in sheet.findall("variable")}
        self.maps = {m.get("name"): {e.get("key"): e.text for e in m.findall("entry")} for sheet in sheets for m in sheet.findall("map")}

    def one(self, text):
        """One condition with nothing around it"""
        name, _, inside = text.partition("(")
        if not name.startswith("String."):
            return bool(self.facts.get(text, False))
        what, _, other = inside.removesuffix(")").partition(",")
        said = str(self.facts.get(what, ""))
        return {"IsEmpty": lambda: not said, "IsEqual": lambda: said.lower() == other.lower(),
                "StartsWith": lambda: said.startswith(other), "EndsWith": lambda: said.endswith(other)}[name.removeprefix("String.")]()

    def true(self, condition):
        """`|` is the last one to join, as in Kodi, and the brackets are square"""
        while "$EXP[" in condition:
            condition = re.sub(r"\$EXP\[(\w+)\]", lambda m: self.expressions[m[1]], condition)
        parts = re.findall(r"[\[\]!+|]|(?:[\w.]+(?:\((?:[^()]|\([^()]*\))*\))?)+", condition)
        check("".join(parts) == re.sub(r"(?<!\w) | (?!\w)", "", condition).replace(" ", ""), f"a condition that is not read: {condition}")
        words = {"[": "(", "]": ")", "!": " not ", "+": " and ", "|": " or "}
        # (only names of this file and the answers above get here)
        return eval("".join(words.get(p) or str(self.one(p)) for p in parts), {"__builtins__": {}})

    def variable(self, name):
        for value in self.variables[name]:
            if value.get("condition") is None or self.true(value.get("condition")):
                return self.says(value.text or "")
        return ""

    def says(self, label):
        out, at = "", 0
        for m in re.finditer(r"\$(VAR|INFO|MAP)\[((?:[^\[\]]|\[CR\])*)\]", label):
            out, at = out + label[at:m.start()], m.end()
            name, *around = m[2].split(",")
            if m[1] == "VAR":
                said = self.variable(name)
            elif m[1] == "INFO":
                said = str(self.facts.get(name, ""))
            else:
                key = str(self.facts.get(around.pop(0).strip(), ""))
                said = self.maps[name].get(key, key)
            if said:
                out += (around[0] if around else "") + said + (around[1] if len(around) > 1 else "")
        out += label[at:]
        check("$" not in out, f"a label that is not read: {out}")
        return out.replace("[CR]", "\n")


SIZE, CODEC, HDR = "ListItem.VideoResolution", "ListItem.AudioCodec", "ListItem.Property(HdrType.1)"
LIBRARY, FILE, ADDON = {"ListItem.DBID": "7"}, {"ListItem.FileNameAndPath": "/storage/a.mkv"}, {"ListItem.FileNameAndPath": "plugin://a/"}
FULL = {SIZE: "4K", HDR: "dolbyvision", CODEC: "truehd_atmos"}
VERSIONS, EXTRAS, SEEN = "ListItem.HasVideoVersions", "ListItem.HasVideoExtras", "Integer.IsGreater(ListItem.Playcount,0)"
# what it is, and what is said: in the corner, after one mark, after two, and under them
TITLES = (
    ({**LIBRARY, **FULL}, ("4K\nDolby Vision\nAtmos", "", "", "")),
    ({**LIBRARY, SIZE: "8K", HDR: "hdr10plus", CODEC: "eac3_ddp_atmos"}, ("8K\nHDR10+\nAtmos", "", "", "")),
    ({**LIBRARY, SIZE: "4K", HDR: "hlg", CODEC: "ac3"}, ("4K\nHLG", "", "", "")),
    ({**LIBRARY, SIZE: "4K", CODEC: "aac"}, ("4K", "", "", "")),
    ({**FILE, SIZE: "1080", HDR: "hdr10", CODEC: "dtshd_ma_x"}, ("HDR10\nDTS:X", "", "", "")),
    ({**LIBRARY, SIZE: "1080", CODEC: "dtshd_ma_x_imax", "ListItem.IsStereoscopic": True}, ("3D\nDTS:X", "", "", "")),
    ({**LIBRARY, SIZE: "4K", CODEC: "truehd", "ListItem.IsStereoscopic": True}, ("4K    3D", "", "", "")),
    ({**LIBRARY, SIZE: "1080", CODEC: "truehd_atmos"}, ("Atmos", "", "", "")),
    ({**LIBRARY, **FULL, SEEN: True}, ("4K\nDolby Vision\nAtmos", "", "", "")),
    ({**LIBRARY, SIZE: "1080", HDR: "dolbyvision", SEEN: True}, ("", "", "", "Dolby Vision")),
    ({**LIBRARY, SIZE: "1080", HDR: "hdr10", SEEN: True}, ("HDR10", "", "", "")),
    ({**LIBRARY, **FULL, VERSIONS: True}, ("", "4K", "", "Dolby Vision\nAtmos")),
    ({**LIBRARY, **FULL, EXTRAS: True}, ("", "4K", "", "Dolby Vision\nAtmos")),
    ({**LIBRARY, **FULL, VERSIONS: True, EXTRAS: True}, ("", "", "4K", "Dolby Vision\nAtmos")),
    ({**LIBRARY, **FULL, VERSIONS: True, EXTRAS: True, "System.GetBool(videolibrary.flattenversions)": True},
     ("", "4K", "", "Dolby Vision\nAtmos")),
    ({**ADDON, **LIBRARY, **FULL}, ("4K\nDolby Vision\nAtmos", "", "", "")),
    # nothing: an ordinary video, a series, and what an add-on says of a file that has not been opened
    ({**LIBRARY, SIZE: "1080", CODEC: "ac3"}, None),
    ({**LIBRARY}, None),
    ({**ADDON, **FULL}, None),
    ({**ADDON, SIZE: "1080", "ListItem.Label": "A film 2160p DV Atmos"}, None),
)


def include(sheets, name):
    found = [i for sheet in sheets for i in sheet.findall(f"include[@name='{name}']")]
    check(len(found) == 1, f"one {name}")
    return found[0]


def params(node):
    return {p.get("name"): p.get("value") or p.text or "" for p in node.findall("param")}


def check_format(sheets):
    # each shape of a card, with the shade of its corner
    cards = [call for sheet in sheets for call in sheet.iter("include") if call.get("content") == "HadesCard"]
    used = {params(include(sheets, "HadesCard"))["corner"]}
    check(params(include(sheets, "HadesCard"))["mask"] == "hades/mask-wide.png" and used == {"hades/corner-wide.png"}, "the wide card")
    for call in cards:
        given = params(call)
        mask, corner = given.get("mask", "hades/mask-wide.png"), given.get("corner", "hades/corner-wide.png")
        check("$" in mask and corner == "$PARAM[corner]" or corner == mask.replace("mask-", "corner-"), f"{mask} with {corner}")
        used.add(corner)
    check(used - {"$PARAM[corner]"} == {f"hades/corner-{kind}.png" for kind in KINDS}, f"a shade for each shape {used}")
    # over the picture and under the marks, only if it is asked for: with it off there is nothing more to draw or to ask
    order = [(i.get("content") or (i.text or "").strip(), i.get("condition")) for i in include(sheets, "HadesCard").iter("include")]
    names = [name for name, _ in order]
    check(names.count("HadesCardFormat") == 1 and names.index("HadesCardGlyph") < names.index("HadesCardFormat") <
          names.index("HadesCardMarks") and dict(order)["HadesCardFormat"] == f"$PARAM[marks] + {SETTING}", f"its place {order}")
    asked = [(i.text or "", i.get("condition")) for i in include(sheets, "HadesCardMarks").iter("include") if "Format" in (i.text or "")]
    check(asked == [("HadesFormatShades", SETTING)], "one shade, not two")
    # the group is the only one that is asked for in each frame
    card = include(sheets, "HadesCardFormat")
    seen = [v.text for v in card.iter("visible")]
    check(seen == ["$EXP[HadesFormatShown]"] and not include(sheets, "HadesFormatLines").findall(".//visible"), f"asked in each frame {seen}")
    check(include(sheets, "HadesFormatShades").findtext("visible") == "![$EXP[HadesFormatShown]]", "the shade of the marks")
    lines = [params(i) for i in card.iter("include") if i.get("content") == "HadesFormatLines"]
    places = [line["text"] for line in lines]
    check(places == [f"$VAR[HadesFormat{name}Var]" for name in ("", "AfterMark", "AfterMarks", "Under", "Under")], f"its lines {places}")
    lefts = [int(line.get("left", 16)) for line in lines]
    check(lefts == [16, 50, 82, 16, 16], f"after the marks, which are 26 wide at 14 and at 46: {lefts}")
    for facts, expected in TITLES:
        title = Title(sheets, facts)
        shown = title.true("$EXP[HadesFormatShown]")
        check(shown == (expected is not None), f"{facts}: shown {shown}")
        if shown:
            said = tuple(title.says(place) for place in places[:4])
            check(said == expected, f"{facts}: {said}")
        wide = Title(sheets, {**facts, SETTING: True}).variable("HadesContinueFactsVar")
        check(wide.rstrip() == "    ".join(filter(None, "\n".join(expected or ()).split("\n"))), f"{facts}: in a line {wide!r}")
        check(Title(sheets, facts).variable("HadesContinueFactsVar") == "", "the card of what is being watched, as it was")


def check_setting(settings, includes):
    """It is off until somebody asks for it, and it says what it does"""
    switch = settings.findall(".//control[@id='717']")
    check(len(switch) == 1 and switch[0].findtext("label") == "$LOCALIZE[66200]" and
          switch[0].findtext("onclick") == "Skin.ToggleSetting(hades_card_format)" and
          switch[0].findtext("selected") == SETTING and not switch[0].findall("visible") and not switch[0].findall("enable"), "its switch")
    helps = [v.text for sheet in includes for v in sheet.iter("value") if v.get("condition") == "Control.HasFocus(717)"]
    check(helps == ["$LOCALIZE[66201]"], f"what it says {helps}")


FAULTS = (  # one thing at a time: the sheet has this, and with that in its place somebody would read something wrong
    ("!String.IsEmpty(ListItem.DBID) | !String.StartsWith(ListItem.FileNameAndPath,plugin://)", "true"),
    ("!String.IsEmpty(ListItem.DBID) | !String.StartsWith(ListItem.FileNameAndPath,plugin://)", "!String.StartsWith(ListItem.FileNameAndPath,plugin://)"),
    ("ListItem.IsStereoscopic | String.EndsWith(ListItem.VideoResolution,K)", "!String.IsEmpty(ListItem.VideoResolution)"),
    ("String.IsEqual(ListItem.AudioCodec,truehd_atmos) | String.IsEqual(ListItem.AudioCodec,eac3_ddp_atmos)", "String.StartsWith(ListItem.AudioCodec,truehd)"),
    ('<entry key="hlg">HLG</entry>', ""),
    ("$VAR[VideoHDRType1Var]$VAR[HadesFormatSoundVar,[CR]]", "$INFO[ListItem.Property(HdrType.1)]$VAR[HadesFormatSoundVar,[CR]]"),
    ("$VAR[HadesFormatSizeVar]$VAR[HadesFormatRestVar,[CR]]", "$VAR[HadesFormatRestVar]"),
    ('condition="$EXP[HadesFormatUnder]">$VAR[HadesFormatRestVar]', 'condition="$EXP[HadesFormatTwoMarks]">$VAR[HadesFormatRestVar]'),
    ('name="corner" value="hades/corner-poster.png"', 'name="corner" value="hades/corner-banner.png"'),
    ("<visible>![$EXP[HadesFormatShown]]</visible>", "<visible>true</visible>"),
    ('<include content="HadesCardFormat" condition="$PARAM[marks] + Skin.HasSetting(hades_card_format)">', '<include content="HadesCardFormat" condition="$PARAM[marks]">'),
    ('<value condition="Skin.HasSetting(hades_card_format) + $EXP[HadesFormatShown]">', '<value condition="$EXP[HadesFormatShown]">'),
    ("<onclick>Skin.ToggleSetting(hades_card_format)</onclick>", "<onclick>Skin.ToggleSetting(hide_mediaflags)</onclick>"),
    ("<selected>Skin.HasSetting(hades_card_format)</selected>", "<selected>!Skin.HasSetting(hades_card_format)</selected>"),
)


def exercise_format(skin):
    texts = {p.name: p.read_text(encoding="utf-8") for p in sorted((skin / "xml").glob("*.xml"))}

    def judge(now):
        roots = {name: ET.fromstring(text.encode()) for name, text in now.items()}
        sheets = [root for root in roots.values() if root.tag == "includes"]
        check_format(sheets)
        check_setting(roots["SkinSettings.xml"], sheets)

    judge(texts)
    for old, new in FAULTS:
        place = [name for name, text in texts.items() if old in text]
        check(place, f"a fault that cannot be made: {old}")
        name = place[0]
        try:
            judge({**texts, name: texts[name].replace(old, new, 1)})
        except AssertionError:
            continue
        raise AssertionError(f"a fault was not found: {new or 'nothing'} instead of {old}")
    print(f"OK the format in the corner of a picture: {len(TITLES)} titles, {len(FAULTS)} negative controls")
