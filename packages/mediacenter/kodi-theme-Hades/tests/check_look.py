# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
"""The look that the user chooses (guilib/HadesLook.h of Kodi) in the skin: its themes, its pages in the settings, the
drawings that Kodi puts in the place of others, and that nothing moves by a time of its own. check_skin.py runs it."""
import re
import struct
import subprocess
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

PACKAGE = Path(__file__).resolve().parent.parent
# what Kodi draws in place of one that an XML names (HadesStyle.h, Piece; kodi-host/look goes through all of them)
KINDS = ("-round", "-straight", "-white", "-round-white", "-straight-white")


def check(ok, detail):
    if not ok:
        raise AssertionError(detail)


def rejected(test):
    try:
        test()
    except AssertionError:
        return
    raise AssertionError("a broken look was accepted")


def check_artwork(names, files):
    """names: the drawings that the XML has; files: those that there are"""
    check(names <= files, f"missing artwork: {sorted(names - files)}")
    stems = {name[:-4] for name in names}
    # (what Eclipse OLED has in the place of the landscape: unlit.py)
    check("meridian" not in stems or "meridian-black.png" in files, "the theme for an OLED has no landscape")
    for name in sorted(files - names - {"meridian-black.png"}):
        stem = name[:-4]
        # (those of the views are named by number, by GUIDialogHadesViews.cpp: check_pieces.py looks for one of no view)
        ours = re.fullmatch(r"r\d\d", stem) or re.fullmatch(r"ground-\w+|view-(guide-)?\d+", stem) or any(
            stem.endswith(kind) and stem[: -len(kind)] in stems for kind in KINDS)
        check(ours, f"unused artwork: {name}")


def check_large(files):
    """The large ones (LARGE_* in HadesStyle.h; kodi-host/look holds that list to this folder): each is a picture that
    there is, in the same shape, and larger than it"""
    folder = PACKAGE / "overlay/media/hades"
    size = lambda path: struct.unpack(">II", path.read_bytes()[16:24])
    for name in sorted(files):
        if name.startswith(("Default", "Overlay")):
            continue
        check((folder / name).is_file(), f"large picture of nothing: {name}")
        (width, height), (wide, high) = size(folder / name), size(folder / "large" / name)
        check(wide >= 1.5 * width and abs(wide * height - high * width) <= 2 * max(width, wide), f"large picture: {name}")


def check_themes(skin, check_palette):
    def read(name):
        data = ET.parse(skin / "colors" / (name + ".xml")).getroot()
        colors = {node.get("name"): node.text for node in data}
        check(data.tag == "colors" and len(data.findall("color")) == len(data) == len(colors), name)
        return colors

    defaults = read("defaults")
    ours = {path.stem for path in (PACKAGE / "overlay/colors").glob("*.xml")}
    check(ours == {"defaults", "Lunar", "Solar", "Eclipse", "Aurora"}, f"themes: {ours}")
    aurora, eclipse = read("Aurora"), read("Eclipse")
    check_palette(aurora, defaults)
    check(len({read(name).get("focus", defaults["focus"]) for name in ("Lunar", "Solar", "Aurora")}) == 3, "distinct focus colors")
    # Eclipse is the look as it comes on black that is off: what is behind, and nothing else
    check(eclipse.get("primary_background") == "FF000000" and eclipse.keys() <= {"primary_background", "special"}, "Eclipse")


def check_window(window):
    """The buttons of the step "your colour" do something: what an include is given goes in as it is, not inside <content>"""
    calls = [call for call in window.iter("include") if call.get("content") == "HadesColourButton"]
    check(len(calls) == 3 and all([n.text for n in call.findall("onclick")] and call.find("content") is None for call in calls),
          "the buttons of the step your colour")


def check_pages(settings, look, variables, english):
    """Every page of the look: it is reached, it goes back to how it comes, and each thing in it has its sentence"""
    pages = {"HadesLookColours": 6, "HadesLookGrounds": 7, "HadesLookShapes": 8, "HadesLookShare": 9}
    used = [node.text for node in settings.iter("include")]
    helps = " ".join(node.get("condition", "") for node in variables.iter("value"))
    items = {node.get("id") for node in settings.findall(".//control[@id='9000']/content/item")}
    ids, heads = [], []
    for name, number in pages.items():
        page = look.find(f"include[@name='{name}']")
        check(page is not None and name in used, f"{name} is not in the settings")
        check(any(f"Container(9000).HasFocus({number})" in (node.text or "") for node in page.iter("visible")), f"{name}: who opens it")
        check(str(number) in items, f"{name}: its line on the left")
        actions = [node.text for node in page.iter("onclick")]
        check(all(re.fullmatch(r"Skin\.HadesLook\([\w, -]+\)|Skin\.HadesReset\(\w+\)|ActivateWindow\(1125\)|SetFocus\(\d+\)", action)
                  for action in actions), f"{name}: {actions}")
        back = [(node.findtext("onclick"), node.findtext("enable")) for node in page.iter("control")
                if (node.findtext("onclick") or "").startswith("Skin.HadesReset(")]
        check(len(back) == 1 and back[0][1] == back[0][0].replace("Reset", "Changed"), f"{name}: the way back, while there is one")
        # a heading has its number too: without one the arrows of the remote control stop at it (ux/menu_reach.py)
        for node in page.iter("control"):
            check(node.get("id") or node.get("type") != "label", f"{name}: a text without its number")
            if node.get("id"):
                (heads if node.get("type") == "label" else ids).append(node.get("id"))
        for call in page.iter("include"):
            numbers = [n.get("value") for n in call.findall("param") if n.get("name") == "id" and (n.get("value") or "").isdigit()]
            check(numbers or call.get("content") != "HadesLookHead", f"{name}: a heading without its number")
            (heads if call.get("content") == "HadesLookHead" else ids).extend(numbers)
        for number_ in re.findall(r"\$LOCALIZE\[(679\d\d)\]", ET.tostring(page, "unicode")):
            check(number_ in english, f"{name}: there is no text {number_}")
    check(len(ids + heads) == len({*ids, *heads}), f"twice: {sorted(i for i in ids + heads if (ids + heads).count(i) > 1)}")
    for control in ids:
        check(control in {"810", "820", "830", "840"} or f"Control.HasFocus({control})" in helps, f"no sentence for {control}")


def check_motion(folder):
    done = subprocess.run([sys.executable, "-I", "-B", PACKAGE / "motion.py", folder], capture_output=True, text=True, check=False)
    check(done.returncode == 0, f"a time by hand: {done.stdout[-400:]}{done.stderr[-400:]}")


def exercise_look(skin, english, check_palette, work):
    check_themes(skin, check_palette)
    xml = skin / "xml"
    settings, look, variables = (ET.parse(xml / f"{name}.xml").getroot() for name in ("SkinSettings", "Includes_HadesLook", "Variables"))
    text = (xml / "Custom_1125_HadesColour.xml").read_text(encoding="utf-8")
    check_window(ET.fromstring(text))
    rejected(lambda: check_window(ET.fromstring(text.replace("<onclick>PreviousMenu</onclick>", "<content />", 1))))
    check_pages(settings, look, variables, english)
    for old, new in (("Control.HasFocus(813)", "Control.HasFocus(1813)"),):
        text = (xml / "Variables.xml").read_text(encoding="utf-8")
        check(old in text, old)
        rejected(lambda: check_pages(settings, look, ET.fromstring(text.replace(old, new)), english))
    text = (xml / "Includes_HadesLook.xml").read_text(encoding="utf-8")
    for old, new in (("Skin.HadesReset(ground)", "Skin.HadesLook(ground,default)"), ("Skin.HadesLook(film)", "RunScript(film)"),
                     ("Skin.HadesChanged(ground)", "Skin.HadesChanged(shape)"),
                     ('<control type="slider" id="814">', '<control type="slider" id="813">'), ("$LOCALIZE[67905]", "$LOCALIZE[67959]")):
        check(old in text, old)
        rejected(lambda: check_pages(settings, ET.fromstring(text.replace(old, new)), variables, english))
    rejected(lambda: check_artwork({"r22.png"}, {"r22.png", "stray.png"}))
    rejected(lambda: check_artwork({"r22.png", "gone.png"}, {"r22.png"}))
    check_artwork({"meridian.png"}, {"meridian.png", "meridian-black.png"})
    rejected(lambda: check_artwork({"meridian.png"}, {"meridian.png"}))
    rejected(lambda: check_large({"stray.png"}))
    unlit = subprocess.run([sys.executable, "-I", "-B", PACKAGE / "unlit.py", PACKAGE / "overlay/media/hades", "--check"], capture_output=True, text=True)
    check(unlit.returncode == 0, unlit.stdout + unlit.stderr)
    check_motion(PACKAGE / "overlay/xml")  # (the windows that are Estuary's as it is have its times: Kodi stops them as well)
    loose = work / "loose-motion"
    loose.mkdir()
    for name in ("Constants_Hades.xml", "Home.xml"):
        (loose / name).write_bytes((xml / name).read_bytes())
    check_motion(loose)
    home = (loose / "Home.xml").read_text(encoding="utf-8")
    once = home.replace('time="HadesTimeMedium"', 'time="317"', 1)
    check(once != home, "a time of Home")
    (loose / "Home.xml").write_text(once, encoding="utf-8")
    rejected(lambda: check_motion(loose))
    print("OK the look: its themes, its pages with their sentences, their drawings, and no time by hand")
