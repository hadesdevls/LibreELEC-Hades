# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""What the windows of the skin and Kodi have to agree on: the settings that the search finds, the rows of the page of a
title, the title on top of a menu, the drawings of the views and the lyrics."""

import copy
import importlib.util
import itertools
import re
import xml.etree.ElementTree as ET
from pathlib import Path

PACKAGE = Path(__file__).resolve().parents[1]
CHOOSES = {"button", "radiobutton", "togglebutton", "slider", "sliderex", "spincontrol", "spincontrolex", "edit", "colorbutton",
           "list", "fixedlist", "wraplist", "panel"}
ROWS = ("5111", "5112", "5113", "5114")


def check(ok, detail):
    if not ok:
        raise AssertionError(detail)


def rejected(test):
    try:
        test()
    except (AssertionError, ValueError):
        return
    raise AssertionError("a fault was not found")


def stage():
    spec = importlib.util.spec_from_file_location("hades_stage", PACKAGE / "stage.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def check_settings(files, told):
    """The list for the search (extras/settings.xml) has all that can be chosen in the window, and it is of this window"""
    window = ET.fromstring(files["xml/SkinSettings.xml"])
    includes = {i.get("name"): i for name, data in files.items() if name.startswith("xml/Includes")
                for i in ET.fromstring(data).findall("include[@name]")}
    # What there is, counted in another way than the one that writes the list: all of the window, and of what it includes
    ids, seen, todo = [], set(), [window.find("controls")]
    while todo:
        for node in todo.pop().iter():
            if node.tag == "control" and node.get("type") in CHOOSES and node.get("id") not in (None, told.get("list")):
                ids.append(node.get("id"))
            name = node.tag == "include" and (node.get("content") or (node.text or "").strip())
            if name in includes and name.startswith("HadesLook") and (name not in seen or node.findall("param[@name='id']")):
                seen.add(name)
                values = {p.get("name"): p.get("value") for p in node.findall("param")}
                inside = copy.deepcopy(includes[name])
                for control in inside.iter("control"):
                    control.set("id", re.sub(r"\$PARAM\[(\w+)\]", lambda m: values.get(m[1], ""), control.get("id") or ""))
                todo.append(inside)
    listed = [setting.get("id") for setting in told.iter("setting")]
    check(len(listed) == len(set(listed)), "a setting is told twice")
    missing, more = set(ids) - set(listed), set(listed) - set(ids)
    check(not missing and not more, f"the search does not know {sorted(missing)}, or knows what is not there: {sorted(more)}")
    pages = window.findall(f".//control[@id='{told.get('list')}']/content/item")
    check([(p.get("position"), p.get("label")) for p in told] ==
          [(str(i), re.search(r"\d+", p.findtext("label"))[0]) for i, p in enumerate(pages)], "the pages are others")
    for page in told:
        names = [(s.get("label"), s.get("of")) for s in page]
        check(all(s.get("label") not in (None, "0") for s in page), "a setting has no name")
        check(len(names) == len(set(names)), f"two settings of a page that cannot be told apart: {names}")


def exercise_settings(skin):
    files = {p.relative_to(skin).as_posix(): p.read_bytes() for p in (skin / "xml").glob("*.xml")}
    told = ET.parse(skin / "extras/settings.xml").getroot()
    check_settings(files, told)
    make = stage().settings
    check(ET.canonicalize(make(files)) == ET.canonicalize((skin / "extras/settings.xml").read_text(encoding="utf-8")), "the list is of another window")

    def changed(old, new):
        text = files["xml/SkinSettings.xml"].decode()
        check(old in text, old)
        return {**files, "xml/SkinSettings.xml": text.replace(old, new, 1).encode()}

    line = '<control type="radiobutton" id="712">'
    # A setting that comes later is in the list that is made then, and the one of before is found to be old
    more = changed(line, line.replace("712", "7999") + "<label>$LOCALIZE[5]</label></control>" + line)
    check_settings(more, ET.fromstring(make(more)))
    rejected(lambda: check_settings(more, told))
    rejected(lambda: check_settings(changed(line, line.replace("712", "7998")), told))
    # One that cannot be told stops the build
    rejected(lambda: make(changed(line, line.replace("712", "7999") + "</control>" + line)))
    rejected(lambda: make(changed(line, line.replace("712", "7999") + "<label>$LOCALIZE[5]</label></control>" +
                                  line.replace("712", "7999") + "<label>$LOCALIZE[5]</label></control>" + line)))
    cut = copy.deepcopy(told)
    cut[0].remove(cut[0][0])
    rejected(lambda: check_settings(files, cut))
    print(f"OK the search knows the {len(list(told.iter('setting')))} settings of the skin, and a list that is old is found")


def moves(node, way, there):
    """Where a direction goes from a control, with only these rows having something"""
    for move in node.findall(way):
        condition = move.get("condition")
        if not condition:
            return move.text
        number = re.fullmatch(r"Integer\.IsGreater\(Container\((\d+)\)\.NumItems,0\)", condition)
        check(number, condition)
        if number[1] in there:
            return move.text
    return None


def check_more(window, info):
    """With any of the four rows, down goes through those that there are, and up comes back the same way"""
    row = info.find("include[@name='HadesMoreRow']/definition")
    lists = {}
    for include in window.iter("include"):
        if include.get("content") == "HadesMoreRow":
            values = {p.get("name"): p.get("value") for p in include.findall("param")}
            text = re.sub(r"\$PARAM\[(\w+)\]", lambda m: values.get(m[1], ""), ET.tostring(row, encoding="unicode"))
            made = ET.fromstring(text)
            lists[values["id"]] = made.find(f".//control[@id='{values['id']}']")
            check(made.find("control/visible").text == f"Integer.IsGreater(Container({values['id']}).NumItems,0)", "a row without anything leaves a gap")
    check(tuple(lists) == ROWS, f"the rows are others, or in another order: {tuple(lists)}")
    cast = window.find(".//control[@id='50']")
    below = [c for c in window.iter("control") if any("5114" in (up.text or "") for up in c.findall("onup"))]
    check(below, "nothing comes back to the rows")
    for count in range(len(ROWS) + 1):
        for there in itertools.combinations(ROWS, count):
            for people in ((), ("50",)):
                at, way = cast, []
                while (to := moves(at, "ondown", there + people)) in lists:
                    check(to not in way, f"{there}: down goes round {way}")
                    way.append(to)
                    at = lists[to]
                check(tuple(way) == there, f"with {there}, down goes to {way}")
                at, back = below[0], []
                while (to := moves(at, "onup", there + people)) in lists:
                    check(to not in back, f"{there}: up goes round {back}")
                    back.append(to)
                    at = lists[to]
                check(tuple(back[::-1]) == there, f"with {there}, up goes to {back}")
                if there:
                    check(to == ("50" if people else "5001"), f"with {there}, up ends in {to}")


def check_arrows(window):
    """The way there and back of a pointer and a finger. The page does not move when a pointer leaves a card"""
    below = "String.IsEmpty(Window(movieinformation).Property(Hades.Info.Below))"
    text = ET.tostring(window, encoding="unicode")
    check("ControlGroup(5100)" not in text and text.count(below) >= 10, "the page goes with the focus, that a pointer takes away")
    cast = window.find(".//control[@id='50']")
    away = [move for move in cast.findall("animation") if move.get("effect") == "slide" and move.get("condition") == "!" + below]
    check(away and int(away[0].get("end").split(",")[1]) + int(cast.findtext("top")) + int(cast.findtext("height")) - 896 <= 0, "the cast, that is not seen, takes the pointer")
    for arrow, shown, there in (("5101", below, "SetFocus(5100)"), ("5102", "!" + below, "SetFocus(50)")):
        group = next((g for g in window.iter("control") if g.find(f"control[@id='{arrow}']") is not None), None)
        check(group is not None and group.findtext("visible").split(" + ")[0] == shown, f"{arrow}: it is seen where it leads nowhere")
        check(group.find(f"control[@id='{arrow}']").findtext("onclick") == there, f"{arrow}: it goes to another place")
        ways = [move for way in ("onup", "ondown", "onleft", "onright") for move in window.iter(way) if move.text == arrow]
        check(not ways, f"{arrow}: a remote stops on it")


def exercise_more(xml):
    window, info = (ET.parse(xml / f"{name}.xml").getroot() for name in ("DialogVideoInfo", "Includes_HadesInfo"))
    check_more(window, info)
    for old, new in (('<param name="down1" value="5113"', '<param name="down1" value="5114"'), ('<param name="up2" value="5111"', '<param name="up2" value="5112"')):
        text = ET.tostring(window, encoding="unicode")
        check(old in text, old)
        rejected(lambda: check_more(ET.fromstring(text.replace(old, new, 1)), info))
    cut = copy.deepcopy(info)
    group = cut.find("include[@name='HadesMoreRow']/definition/control")
    group.remove(group.find("visible"))
    rejected(lambda: check_more(window, cut) if group.find("visible") is not None else check(False, "no visible"))
    check_arrows(window)
    for old, new in (("!String.IsEmpty(Window(movieinformation).Property(Hades.Info.Below))", "ControlGroup(5100).HasFocus"),
                     ("<onclick>SetFocus(5100)</onclick>", "<onclick>SetFocus(4000)</onclick>"), ("<ondown>4000</ondown>", "<ondown>5101</ondown>"),
                     ('end="0,-400"', 'end="0,-100"')):
        text = ET.tostring(window, encoding="unicode")
        check(old in text, old)
        rejected(lambda: check_arrows(ET.fromstring(text.replace(old, new))))
    print("OK the rows of the page of a title: any of them, down and back, also with a pointer")


def check_menu(window):
    """One picture at most and one place for the words, whatever the menu is of, and all inside its panel"""
    head = window.find(".//control[@id='997']")
    check(head is not None and head.findtext("visible") == "!String.IsEmpty(Window.Property(Hades.Menu.Title))", "there is no title on top of the menu")
    shape = "Window.Property(Hades.Menu.Shape)"
    for wanted in ("", "poster", "still", "square"):
        condition = f"String.IsEqual({shape},{wanted})" if wanted else f"String.IsEmpty({shape})"
        parts = [c for c in head.findall("control") if c.findtext("visible") == condition]
        words = [c for c in parts if c.find("include[@content='HadesMenuTitle']") is not None]
        check(len(words) == 1 and len(parts) == (2 if wanted else 1), f"a menu with a {wanted or 'name alone'}: {len(parts)} parts")
        left, width = (int(words[0].findtext(key)) for key in ("left", "width"))
        check(left + width <= 584 and int(words[0].find("include/param[@name='width']").get("value")) <= width, f"{wanted}: its words go out of the panel")
        for part in parts:
            check(part is words[0] or int(part.findtext("left")) + int(part.findtext("width")) < left, f"{wanted}: its picture is under its words")
            check(int(part.findtext("top")) + int(part.findtext("height")) <= 141, f"{wanted}: it goes over the line")


def exercise_menu(xml):
    window = ET.parse(xml / "DialogContextMenu.xml").getroot()
    check_menu(window)
    text = ET.tostring(window, encoding="unicode")
    for old, new in (("Shape),still)", "Shape),poster)"), ("<width>348</width>", "<width>448</width>"), ("<left>120</left>", "<left>20</left>"),
                     ("String.IsEmpty(Window.Property(Hades.Menu.Shape))", "false")):
        check(old in text, old)
        rejected(lambda: check_menu(ET.fromstring(text.replace(old, new, 1))))
    print("OK a menu says which title it is of: with a poster, a still, a cover or only its name")


def check_views(windows, pictures, menu):
    """Each view that a window has is in the chooser with its drawing"""
    for name, window in windows.items():
        views = [v.strip() for v in (window.findtext("views") or "").split(",") if v.strip()]
        guide = "guide-" if name.startswith("MyPVRGuide") else ""
        gone = [view for view in views if f"view-{guide}{view}.png" not in pictures]
        check(not gone, f"{name}: there is no drawing of the views {gone}")
    buttons = [c for c in menu.iter("control") if c.get("id") == "6051"]
    check(buttons and all(b.findtext("onclick") == "ActivateWindow(hadesviews)" for b in buttons), "the options of a list do not open the views")


def exercise_views(skin):
    windows = {p.name: tree for p in (skin / "xml").glob("*.xml") if (tree := ET.parse(p).getroot()).tag == "window" and tree.find("views") is not None}
    check(len(windows) > 12, sorted(windows))
    pictures = {p.name for p in (skin / "media/hades").glob("view-*.png")}
    menu = ET.parse(skin / "xml/Includes_MediaMenu.xml").getroot()
    check_views(windows, pictures, menu)
    for one in sorted(pictures):
        used = one[5:-4].removeprefix("guide-")
        check(any(used in re.split(r"[ ,]+", w.findtext("views")) for w in windows.values()), f"{one} is of no view")
    rejected(lambda: check_views(windows, pictures - {"view-500.png"}, menu))
    cut = copy.deepcopy(menu)
    next(c for c in cut.iter("control") if c.get("id") == "6051").find("onclick").text = "Container.NextViewMode"
    rejected(lambda: check_views(windows, pictures, cut))
    print(f"OK the {len(pictures)} views, each one with its drawing")


def check_lyrics(texts):
    # Over them there can be the controls of the music, which are another window with no such property
    loose = [name for name, text in texts.items() if "Window.Property(Hades.Lyrics" in text]
    check(not loose, f"the lyrics are asked to the window on top: {loose}")
    button = ET.fromstring(texts["MusicOSD.xml"]).find(".//control[@id='70055']")
    opens = {click.text: click.get("condition") for click in button.findall("onclick")}
    check("!String.IsEmpty(MusicPlayer.Lyrics)" in opens["ActivateWindow(hadeslyrics)"], "the lyrics are opened for a song without them")
    check(all("String.IsEmpty(MusicPlayer.Lyrics)" in condition for text, condition in opens.items() if "LyricScript" in text), "an add-on is asked for what the song has")


def exercise_lyrics(xml):
    texts = {p.name: p.read_text(encoding="utf-8") for p in xml.glob("*.xml")}
    check_lyrics(texts)
    for name, old, new in (("DialogHadesLyrics.xml", "Window(hadeslyrics).Property", "Window.Property"), ("MusicOSD.xml", "!String.IsEmpty(MusicPlayer.Lyrics)", "true")):
        check(old in texts[name], old)
        rejected(lambda: check_lyrics({**texts, name: texts[name].replace(old, new)}))
    print("OK the lyrics: those of the song before those of an add-on, and also under the controls")


def exercise_pieces(skin):
    exercise_settings(skin)
    exercise_more(skin / "xml")
    exercise_menu(skin / "xml")
    exercise_views(skin)
    exercise_lyrics(skin / "xml")
