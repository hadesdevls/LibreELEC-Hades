# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
"""The add-on that tools/hades-skin makes.
    made_test.py <tools/hades-skin> <kodi> <base> <work> made                    the same twice, and what is in it
    made_test.py <tools/hades-skin> <kodi> <base> <work> kodi <commit> ...       all that it asks for is in each Kodi
    made_test.py <tools/hades-skin> <kodi> <base> <work> faults                  and what is not would be found
<kodi> has the source of Kodi in Hades and answers to git; <base> is the Kodi that it is made from."""
import re
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path
from xml.etree import ElementTree as ET

TOOL, KODI, BASE, WORK = Path(sys.argv[1]), Path(sys.argv[2]), sys.argv[3], Path(sys.argv[4])
sys.path.insert(0, str(TOOL))
import check as checker  # noqa: E402
import font  # noqa: E402
import kodi_words  # noqa: E402
import lines  # noqa: E402
import names  # noqa: E402
import words  # noqa: E402

THEME = TOOL.parents[1] / "packages/mediacenter/kodi-theme-Hades"
done = wrong = 0


def check(name, ok, said=""):
    global done, wrong
    done += 1
    if not ok:
        wrong += 1
        print(f"FAIL: {name}: {str(said)[:300]}")


def make(name):
    folder = WORK / name
    shutil.rmtree(folder, ignore_errors=True)
    made = subprocess.run([sys.executable, "-I", "-B", str(TOOL / "make.py"), str(KODI), BASE, str(folder)], capture_output=True, text=True)
    if made.returncode:
        sys.exit("FAIL: it is not made: " + made.stderr.strip().splitlines()[-1])
    return next(folder.glob("*.zip")), folder / "skin.hades.addon"


def the_made():
    first, folder = make("one")
    second, _ = make("two")
    check("the same sources make the same bytes", first.read_bytes() == second.read_bytes(), (first, second))
    with zipfile.ZipFile(first) as archive:
        packed = {info.filename: archive.read(info) for info in archive.infolist()}
        check("one date for all", len({info.date_time for info in archive.infolist()}) == 1)
    loose = {f"skin.hades.addon/{path.relative_to(folder).as_posix()}": path.read_bytes() for path in folder.rglob("*") if path.is_file()}
    check("the zip has the folder of the add-on and nothing else", packed == loose, set(packed) ^ set(loose))
    kinds = {Path(name).suffix for name in packed}
    check("only text, pictures and letters", kinds <= {".xml", ".po", ".png", ".jpg", ".ttf", ".txt", ".xsp"}, kinds)
    check("no picture is packed as only a program of Kodi can", not [name for name in packed if name.endswith(".xbt")])
    root = ET.fromstring(packed["skin.hades.addon/addon.xml"])
    check("it is not the skin of the image", root.get("id") == "skin.hades.addon", root.get("id"))
    # (what Estuary has a name for, in the Kodi that it goes to: a map shows the rest as the file says it, "flac")
    official = subprocess.run(["git", "-C", str(KODI), "show", f"{BASE}:addons/skin.estuary/xml/Includes_Maps.xml"], capture_output=True, text=True, check=True).stdout
    named = {one.get("key") for one in ET.fromstring(official).findall("map[@name='DefaultCodecMap']/entry")}
    ours = {one.get("key"): one.text for one in ET.fromstring(packed["skin.hades.addon/xml/Includes_Maps.xml"]).findall("map[@name='DefaultCodecMap']/entry")}
    check("every codec that Estuary names has a name", len(named) > 30 and named <= set(ours), sorted(named - set(ours)))
    check("and none is written in small letters alone", not [text for text in ours.values() if text == text.lower()], sorted(ours.values()))
    points = [one.get("point") for one in root.findall("extension")]
    check("it is a skin, and it runs nothing", points == ["xbmc.gui.skin", "xbmc.addon.metadata"], points)
    check("it asks for no other add-on", [one.get("addon") for one in root.iter("import")] == ["xbmc.gui"])
    for one in root.find(".//assets"):
        check(f"{one.text} is there", f"skin.hades.addon/{one.text}" in packed)
    # (Kodi writes the letters wider by what the proportion that is said differs from that of the size)
    for one in root.iter("res"):
        a, b = map(int, one.get("aspect").split(":"))
        check(f"the proportion of {one.get('width')}x{one.get('height')}", a * int(one.get("height")) == b * int(one.get("width")), one.attrib)
    texts = {name.split("/")[2].split(".")[-1]: words.catalog(data.decode()) for name, data in packed.items() if name.endswith(".po")}
    english = texts["en_gb"]
    check("every language of Kodi", len(texts) > 70, len(texts))
    check("every language has the same texts", all({n: one[0] for n, one in other.items()} == {n: one[0] for n, one in english.items()}
                                                   for other in texts.values()))
    few = {language: sum(bool(one[1]) for one in texts[language].values()) for language in ("es_es", "es_mx", "de_de", "fr_fr", "pt_br", "it_it")}
    check("whole in the languages that Hades is written in", min(few.values()) > .97 * len(english), (few, len(english)))
    letters = font.Font((folder / "fonts/HadesSans-Regular.ttf").read_bytes())
    plain = set("".join(one[1] for language in ("es_es", "pl_pl", "cs_cz", "tr_tr", "ru_ru", "el_gr", "vi_vn", "hu_hu") for one in texts[language].values()))
    missing = {one for one in plain if ord(one) > 32 and ord(one) not in letters.cmap}
    check("its letters are enough for Latin, Cyrillic and Greek", not missing, missing)
    # (the skin of the image says the weight of each one: here each one asks for the file that has it)
    image = {(one.get("id"), of.findtext("name")): (of.findtext("filename"), int(of.findtext("weight", "400")))
             for one in ET.parse(THEME / "overlay/xml/Font.xml").getroot().iter("fontset") for of in one.iter("font")}
    called = {weight: f"HadesSans-{name}.ttf" for weight, name in font.WEIGHTS.items()}
    letters = {(one.get("id"), of.findtext("name")): of.findtext("filename")
               for one in ET.fromstring(packed["skin.hades.addon/xml/Font.xml"]).iter("fontset") for of in one.iter("font")}
    lost = {key: name for key, name in letters.items() if key in image and image[key][0].startswith("Jost") and name != called[image[key][1]]}
    check("every letter keeps its weight", not lost and set(called.values()) <= set(letters.values()), lost)
    pages = {name: ET.fromstring(packed[f"skin.hades.addon/xml/{name}.xml"]) for name in ("VideoOSD", "DialogSeekBar")}
    dots = [node for node in pages["VideoOSD"].iter("textureslidernib") if node.text == "hades/dot.png"]
    bar = next(node for node in pages["DialogSeekBar"].iter("control") if node.get("id") == "401")
    check("the progress of a film has one dot", dots and all(node.get("colordiffuse") == "00FFFFFF" for node in dots) and
          any("hades_arrows" in node.text for node in bar.findall("visible")), [ET.tostring(node) for node in dots])
    # (the image has the letters of a list over its bar: without them, it is the bar that is seen)
    lists = {name: ET.fromstring(packed[f"skin.hades.addon/xml/{name}.xml"]) for name in ("Includes", "View_50_List")}
    bars = [bar for page in lists.values() for bar in page.iter("control") if bar.get("id") in ("531", "5199", "$PARAM[list_id]600")]
    gone = [move.get("condition") for bar in bars for move in bar.findall("animation") if "HasFocus" in move.get("condition", "")]
    check("the bar of a list is seen while it has the focus", len(bars) == 3 and not gone, (len(bars), gone))
    # (Kodi gives a recording without a picture the logotype of its channel, which does not fill a card)
    still = [(name, value) for name, data in packed.items() if name.endswith(".xml") for one in ET.fromstring(data).iter("variable")
             if one.get("name") == "HadesStillVar" for value in one]
    asks = sum(data.count(b"$VAR[HadesStillVar]") for name, data in packed.items() if name.endswith(".xml"))
    check("a recording shows its own picture, and not the logotype of its channel", asks > 4 and
          [(value.text, "String.IsEqual(ListItem.Icon,ListItem.ChannelLogo)" in value.get("condition")) for _, value in still] ==
          [("$INFO[ListItem.Icon]", True)], (asks, still))
    # (Kodi takes a property that is only a number for the text that has it)
    menus = {}
    for name, number, places in names.LISTS:
        page = ET.fromstring(packed[f"skin.hades.addon/xml/{name}"])
        menu = next(node for node in page.iter("control") if node.get("id") == number and node.get("type") == "list")
        for item in menu.findall("content/item"):
            for place in places:
                said = next((one.text for one in item.findall("property") if one.get("name") == f"name{place}"), None) or ""
                text = re.fullmatch(r"\$LOCALIZE\[(\d+)\]", said)
                menus[name, item.findtext("label"), place] = \
                    {language: one[int(text[1])][1] or one[int(text[1])][0] for language, one in texts.items()} if text else said
    lost = {key: ways for key, ways in menus.items() if ways != "$NUMBER[1]" and not (isinstance(ways, dict) and set(ways.values()) <= {"1", "2", "3"})}
    check("every name of a menu says how it goes in every language", len(menus) > 40 and not lost, (len(menus), lost))
    # (Home is a short word in English and in German, and two long ones in Russian)
    first = {language: menus["Home.xml", "$LOCALIZE[10000]", 184][language] for language in ("en_gb", "de_de", "ru_ru")}
    check("and is smaller where it is long", first == {"en_gb": "1", "de_de": "1", "ru_ru": "2"}, first)
    high = lines.Lines(ET.fromstring(packed["skin.hades.addon/xml/Font.xml"]), lines.tall(font.Font(packed["skin.hades.addon/fonts/HadesSans-Regular.ttf"])))
    asked = [node for name in ("DialogAddonInfo", "DialogMusicInfo", "DialogVideoInfo", "DialogPVRInfo", "SkinSettings", "SettingsCategory")
             for node in ET.fromstring(packed[f"skin.hades.addon/xml/{name}.xml"]).iter("control") if node.get("type") == "textbox"]
    cut = [ET.tostring(node, "unicode") for node in asked if high.whole(int(node.findtext("height")), node.findtext("font")) != int(node.findtext("height"))]
    check("no text ends in a slice of a line", len(asked) > 15 and not cut, (len(asked), cut))
    said = packed["skin.hades.addon/LICENSE.txt"].decode()
    for of in ("Estuary", "Attribution-ShareAlike 4.0 International", "GNU GENERAL PUBLIC LICENSE", "SIL Open Font License", "Apache"):
        check(f"its licence speaks of {of}", of.lower() in said.lower())
    check("the licences of the letters go with them", {"HadesSans-OFL.txt", "Roboto-LICENSE.txt"} <= {Path(name).name for name in packed})
    logos = [name for name, data in packed.items() if name.endswith(".xml") and b"vendor_" in data]
    check("nothing shows the mark of Kodi as its own", not logos, logos)


def the_kodi(commits):
    _, folder = make("kodi")
    for commit in commits:
        kodi = kodi_words.Kodi(KODI, commit)
        found = checker.Estuary(kodi).judge(folder)
        for what, where in sorted(found.items())[:20]:
            print(f"  {where}: {what}")
        check(f"all that it asks for is in Kodi {commit[:10]}", not found, f"{len(found)} are not")
        for head, now in kodi.remembered.items():
            check(f"{head} of Kodi {commit[:10]} is as kodi_words.py says", kodi_words.READ[head] == now, now)
    check("something was read", len(kodi.strings) > 4000 and len(kodi.windows_files) > 60, (len(kodi.strings), len(kodi.windows_files)))


H, A = "xml/Home.xml", "xml/Includes_Home.xml"
FAULTS = [
    # what is wrong, in which file, what is there, what is written instead, and what has to be said. FREE: a number of the texts
    # of a skin that this one does not have
    ("a condition", H, "Player.HasMedia", "Player.HasMovies", r"condition: .*player\.hasmovies"),
    ("a condition cut short", H, "<visible>!Player.HasMedia", "<visible>[!Player.HasMedia", r"condition"),
    ("a label", "xml/SkinSettings.xml", "$INFO[Skin.String(HomeFanart.path)]", "$INFO[Skin.Text(HomeFanart.path)]", r"label: .*skin\.text"),
    ("an order", H, ">ActivateWindow(Videos,sources://video/,return)<", ">OpenWindow(Videos,sources://video/,return)<", r"order: .*openwindow"),
    ("a window", H, ">ActivateWindow(Videos,sources://video/,return)<", ">ActivateWindow(HadesPage)<", r"order: .*hadespage"),
    ("a text of Kodi in Hades", H, "$LOCALIZE[342]", "$LOCALIZE[63700]", r"the text 63700 is not in Kodi"),
    ("a text of the skin", H, "$LOCALIZE[342]", "$LOCALIZE[FREE]", r"the text FREE is not in the skin"),
    ("the name of a view", "xml/View_53_Shift.xml", 'label="31100"', 'label="FREE"', r"the text FREE is not in the skin"),
    ("a control", H, 'type="panel"', 'type="carousel"', r"a control carousel"),
    ("a tag", A, "<aligny>center</aligny>", "<middle>center</middle>", r"the tag <middle>"),
    ("an attribute", H, ' center="auto"', ' centre="auto"', r"the attribute centre"),
    ("an animation", H, '<animation effect="fade"', '<animation effect="melt"', r"the animation melt"),
    ("a font", A, "<font>HadesTab</font>", "<font>HadesTabs</font>", r"the font HadesTabs is not there"),
    ("a weight, that only Kodi in Hades reads", "xml/Font.xml", "</size>", "</size><weight>500</weight>", r"the tag <weight> of a font"),
    ("a style of the letters", "xml/Font.xml", "<style>normal</style>", "<style>heavy</style>", r"the style heavy of a font"),
    ("a colour", A, "<shadowcolor>text_shadow</shadowcolor>", "<shadowcolor>text_shade</shadowcolor>", r"the colour text_shade is not there"),
    ("a picture", H, "hades/logo.png", "hades/logos.png", r"the picture hades/logos\.png is not there"),
    ("an include", H, "<include>DefaultBackground</include>", "<include>OtherBackground</include>", r"OtherBackground"),
    ("a variable", H, "$VAR[HomeFanartVar]", "$VAR[HomeFanartVars]", r"the variable HomeFanartVars is not there"),
    ("where a key leads", A, "<onleft>700</onleft>", "<onleft>7999</onleft>", r"onleft leads to the control 7999"),
    ("a button that does nothing", H, "<controls>", '<controls><control type="button" id="4321"><width>9</width></control>', r"the button 4321 does nothing"),
    ("a row that the keys do not leave", "xml/Includes_HadesHome.xml", "\t\t\t</control>\n\t\t\t<nested />", "\t\t\t<nested /></control>\n",
     r"the list 282\d+ cannot be left"),
    ("a card of the settings", "xml/Settings.xml", "$LOCALIZE[14220]", "$LOCALIZE[14206]", r"has no category 14206"),
    ("a variable that asks for itself", "xml/Variables.xml", '<variable name="HadesCaptionVar">', '<variable name="HadesCaptionVar"><value condition="Player.HasMedia">$VAR[HadesCaptionVar]</value>',
     r"variables that ask for themselves"),
    ("the name of the system", "language/resource.language.es_es/strings.po", 'msgstr "', 'msgstr "LibreELEC Hades: ', r"a text says LibreELEC Hades"),
    ("a text for nobody", "language/resource.language.en_gb/strings.po", 'msgctxt "#31', 'msgctxt "#FREE"\nmsgid "One"\nmsgstr ""\n\nmsgctxt "#31',
     r"nothing asks for the text FREE"),
    ("a window that is not there", "xml/MyWeather.xml", None, None, r"the window MyWeather\.xml is not there"),
    ("a window for nobody", "xml/Extra.xml", None, "<window><controls/></window>", r"nothing opens Extra\.xml"),
]


def the_faults():
    _, folder = make("faults")
    estuary = checker.Estuary(kodi_words.Kodi(KODI, BASE))
    judge = estuary.judge
    check("with no fault, nothing is said", not judge(folder))
    # (nor one that Estuary has and does not use: what is wrong there too is not said)
    texts = (folder / "language/resource.language.en_gb/strings.po").read_text(encoding="utf-8")
    free = next(str(number) for number in words.SKIN if f'msgctxt "#{number}"' not in texts and
                f"nothing asks for the text {number}" not in estuary.wrong)
    for name, file, old, new, asked in FAULTS:
        new, asked = new and new.replace("FREE", free), asked.replace("FREE", free)
        path = folder / file
        before = path.read_text(encoding="utf-8") if path.is_file() else None
        if old is None and new is None:
            path.unlink()
        elif old is None:
            path.write_text(new, encoding="utf-8")
        else:
            if old not in before:
                check(name, False, f"{file} no longer has {old}")
                continue
            # (the first empty text of a catalogue is of its head)
            at = before.index(old, before.index("#31") if file.endswith(".po") else 0)
            path.write_text(before[:at] + new + before[at + len(old):], encoding="utf-8")
        found = judge(folder)
        if not any(re.search(asked, what, re.I) for what in found):
            check(name, False, f"what is said is {list(found)[:3]}")
        else:
            check(name, True)
        if before is None:
            path.unlink()
        else:
            path.write_text(before, encoding="utf-8")
    check("and with them out again, nothing", not judge(folder))


{"made": the_made, "kodi": lambda: the_kodi(sys.argv[6:]), "faults": the_faults}[sys.argv[5]]()
print(f"{'FAILED' if wrong else 'PASSED'}: {wrong} failed of {done}")
sys.exit(1 if wrong else 0)
