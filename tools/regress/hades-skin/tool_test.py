# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
"""The pieces of tools/hades-skin, each on something small.   tool_test.py <tools/hades-skin> <group>"""
import io
import itertools
import random
import sys
from pathlib import Path
from types import SimpleNamespace
from xml.etree import ElementTree as ET

from PIL import Image, ImageChops, ImageDraw, ImageFont

sys.path.insert(0, sys.argv[1])
import font  # noqa: E402
import lines  # noqa: E402
import logic  # noqa: E402
import moves  # noqa: E402
import names  # noqa: E402
import prune  # noqa: E402
import skin_tree  # noqa: E402
import wide  # noqa: E402
import words  # noqa: E402

done = wrong = 0


def check(name, ok, said=""):
    global done, wrong
    done += 1
    if not ok:
        wrong += 1
        print(f"FAIL: {name}: {said}")


def fails(name, what, text):
    try:
        said = what()
    except ValueError as error:
        check(name, text in str(error), error)
    else:
        check(name, False, f"nothing was said, and it gave {said}")


def xml(text):
    return ET.fromstring(text)


def flat(node):
    return "".join(ET.tostring(node, "unicode").split())


def the_conditions():
    def value(tree, given):
        if isinstance(tree, (bool, str)):
            return tree if isinstance(tree, bool) else given[tree]
        kind, parts = tree
        if kind == "!":
            return not value(parts, given)
        return (any if kind == "|" else all)(value(part, given) for part in parts)
    parts = ["Skin.HasSetting(a)", "String.IsEqual(Container(5).ListItem.Label,x + y | [z])", "$EXP[b]", "Player.HasMedia"]
    rng = random.Random(31)

    def some(deep):
        way = rng.random()
        if deep == 0 or way < .25:
            return rng.choice(parts)
        if way < .4:
            return f"![{some(deep - 1)}]"
        return "[" + rng.choice([" + ", " | "]).join(some(deep - 1) for _ in range(rng.randint(2, 3))) + "]"
    bad = None
    for _ in range(3000):
        text = some(3)
        said = {part: rng.choice([None, None, True, False]) for part in parts}
        result, changed = logic.known(text, said.get)
        for values in itertools.product([False, True], repeat=len(parts)):
            given = {part: said[part] if said[part] is not None else one for part, one in zip(parts, values)}
            now = result if isinstance(result, bool) else value(logic.parse(result), given)
            if now != value(logic.parse(text), given):
                bad = (text, said, result)
        if isinstance(result, str) and any(said[part] is not None and part in logic.tokens(result) for part in parts):
            bad = (text, said, result)
        if not changed and result != text:
            bad = (text, said, result)
    check("a condition with some of it known is worth the same", bad is None, bad)
    tell = {"off": False, "on": True}.get
    for text, result in (("off | b", "b"), ("[off + b] | !c", "!c"), ("on + b", "b"), ("![off]", True), ("b + off", False),
                         ("!off + [b | c] + on", "b | c"), ("[b | c] + d", "[b | c] + d")):
        check(f"the condition {text}", logic.known(text, tell)[0] == result, logic.known(text, tell))
    for text in ("a + ", "[a | b", "a b]", "a | + b", "(a"):
        try:
            logic.parse(text)
        except ValueError:
            check("a condition that is broken", True)
        else:
            check("a condition that is broken", False, text)


def the_movement():
    files = {"Constants.xml": xml('<includes><constant name="HadesTimeShort">200</constant></includes>'),
             "a.xml": xml('<window><controls><control type="image"><animation effect="slide" time="HadesTimeShort" delay="80">Visible</animation>'
                          '<animation effect="fade" time="200" delay="400">Visible</animation><fadetime>HadesTimeShort</fadetime>'
                          '<animation effect="rotate" time="900" loop="true" condition="a | b">Conditional</animation>'
                          '<scrolltime tween="cubic" easing="out">HadesTimeShort</scrolltime></control></controls></window>')}
    said = moves.Moves(files).run()

    def value(motion, name):
        return next((one.text for one in said[moves.FILES[motion]].findall("constant") if one.get("name") == name), None)
    for motion, name, asked in (("", "HadesMove200", "200"), ("soft", "HadesMove200", "0"), ("none", "HadesMove200", "0"),
                                ("", "HadesFade200", "200"), ("soft", "HadesFade200", "200"), ("none", "HadesFade200", "0"),
                                ("", "HadesMoveWait80", "80"), ("soft", "HadesMoveWait80", "0"), ("none", "HadesFadeWait400", "400")):
        check(f"{name} with the movement {motion or 'whole'}", value(motion, name) == asked, value(motion, name))
    text = flat(files["a.xml"])
    check("what beats stays still with less movement", "condition=\"[a|b]+String.IsEmpty(Skin.String(" in text, text)
    check("no time is left that is always the same", 'time="200"' not in text and ">HadesTimeShort<" not in text, text)
    check("how a list moves is asked for by its name", "<include>HadesScrollCubicOut200</include>" in text, text)
    still = [one.findtext("scrolltime") for one in said[moves.FILES["none"]].findall("include")]
    check("a list does not move with none", still == ["0"], still)
    fails("something that beats always", lambda: moves.Moves({"a.xml": xml(
        '<window><animation effect="fade" loop="true">WindowOpen</animation></window>')}).run(), "beats")


def the_rest_goes():
    files = {"Includes.xml": xml(
        '<includes><include name="A"><include content="B$PARAM[x]"/></include><include name="B1"><control type="image"><visible>$EXP[E]</visible>'
        '</control></include><include name="C1"/><include name="Never"><control/></include><expression name="E">true</expression>'
        '<expression name="F">true</expression><variable name="V"><value>$VAR[W]</value></variable><variable name="W"><value>1</value></variable>'
        '<constant name="K">5</constant><constant name="L">5</constant></includes>'),
        "Home.xml": xml('<window><controls><include content="A"><param name="x" value="1"/></include><include>C1</include>'
                        '<control type="label"><label>$VAR[V]</label><width>K</width></control></controls></window>')}
    pruner = prune.Prune(files, ["width"], [])
    while pruner.run():
        pass
    left = {one.get("name") for one in files["Includes.xml"]}
    check("what is asked for stays", left >= {"A", "B1", "E", "V", "W", "K"}, left)
    check("what nothing asks for goes", not left & {"Never", "F", "L"}, left)
    check("what is empty goes, and who asks for it", "C1" not in left and "C1" not in flat(files["Home.xml"]), left)


def the_windows():
    files = {"Includes.xml": xml(
        '<includes><default type="label"><font>f</font></default><constant name="K">5</constant><expression name="E">[a | $EXP[G]]</expression>'
        '<expression name="G">b</expression><include name="A"><param name="x">7</param><param name="y"/><definition>'
        '<control type="label" id="$PARAM[x]"><label>$PARAM[y]</label><visible>$EXP[E] + c</visible><nested/></control></definition></include></includes>'),
        "Home.xml": xml('<window><controls><include content="A"><param name="y" value="z"/><width>K</width></include></controls></window>')}
    tree = skin_tree.Skin(files, ["width"], [])
    root = tree.window("Home.xml")
    one = root.find(".//control")
    check("a parameter that is not given has its own value", one.get("id") == "7", ET.tostring(root))
    check("one that is given has the one given", one.findtext("label") == "z", ET.tostring(root))
    check("what is within goes to its place, with its constant", one.findtext("width") == "5", ET.tostring(root))
    check("an expression with another in it", "".join(one.findtext("visible").split()) == "[[a|[b]]]+c", one.findtext("visible"))
    check("what every control of its kind has", one.findtext("font") == "f", ET.tostring(root))
    check("nothing is wrong", not tree.wrong, tree.wrong)
    files["Home.xml"].find("controls").append(xml("<include>Nobody</include>"))
    tree = skin_tree.Skin(files)
    tree.window("Home.xml")
    check("an include that is not there is said", any("Nobody" in one for one in tree.wrong), tree.wrong)


def the_middle():
    page = ('<control type="grouplist"><left>96</left></control>', '<control type="button"/>')

    def of(inside, includes="", name="Home.xml"):
        files = {"Includes.xml": xml(f"<includes>{includes}</includes>"), name: xml(f"<window><controls>{inside}</controls></window>")}
        wide.middle(files)
        return files

    def middle(inside):
        return f'<control type="group"><centerleft>50%</centerleft><width>1920</width>{inside}</control>'
    back = "<include>DefaultBackground</include>"
    behind = ('<include name="DefaultBackground"><definition><control type="videowindow"><width>100%</width></control>'
              '<control type="image"/></definition></include>')
    given = of(back + "".join(page), behind)["Home.xml"]
    asked = xml(f"<window><controls>{back}{middle(''.join(page))}</controls></window>")
    check("a page is in the middle, and what is behind it is not", flat(given) == flat(asked), flat(given))
    veil = '<control type="image"><left>0</left><width>100%</width></control>'
    given = of(f'<control type="group">{veil}{page[0]}</control>')["Home.xml"]
    asked = xml(f'<window><controls><control type="group">{veil}{middle(page[0])}</control></controls></window>')
    check("a picture from side to side stays within its group", flat(given) == flat(asked), flat(given))
    screen = '<control type="group"><centerleft>50%</centerleft><width>100%</width>{}</control>'
    middling = '<control type="image"><centerleft>50%</centerleft><width>1728</width></control>'
    given = of(screen.format(middling + page[0]))["Home.xml"]
    asked = xml(f"<window><controls>{screen.format(middling + middle(page[0]))}</controls></window>")
    check("a group as wide as the screen, that says where its middle is, has its page in it", flat(given) == flat(asked), flat(given))
    side = '<control type="group"><include>MediaMenuCommon</include></control>'
    given = of(page[0] + side)["Home.xml"]
    asked = xml(f"<window><controls>{middle(page[0])}{side}</controls></window>")
    check("the menu at the side stays at its side", flat(given) == flat(asked), flat(given))
    files = of("<include>Page</include>", f'<include name="Page"><control type="group">{veil}{page[0]}</control></include>')
    check("an include with something from side to side is settled within", "50%" in flat(files["Includes.xml"]) and "50%" not in flat(files["Home.xml"]),
          flat(files["Includes.xml"]))
    given = of(page[0], name="Pointer.xml")["Pointer.xml"]
    check("the pointer has its place in the screen", "50%" not in flat(given), flat(given))
    fails("an include of the whole screen in a page", lambda: of(
        f'<include>Page</include><control type="group"><centerleft>50%</centerleft><width>1920</width><control type="list"><include>Page</include></control></control>',
        f'<include name="Page"><control type="group">{veil}{page[0]}</control></include>'), "as wide as the screen")

    def onward(inside):
        return f'<control type="group"><left>50%</left><width>50%</width><control type="group"><left>-960</left><right>0</right>{inside}</control></control>'

    def shelf(edge):
        return f'<control type="list"><left>82</left>{edge}<itemlayout width="224"/></control>'

    def made(*what):
        try:
            return of(*what)
        except ValueError as error:  # (the tool stops when a row is left that is cut)
            return dict.fromkeys(("Home.xml", "Includes.xml"), ET.Element("stopped", why=str(error)))

    def within(includes):
        return flat(xml(f"<includes>{includes}</includes>"))[len("<includes>"):-len("</includes>")]
    label = '<control type="label"><right>96</right><width>200</width></control>'
    given = made(page[0] + f'<control type="group">{label}{shelf("<width>1838</width>")}</control>')["Home.xml"]
    asked = xml("<window><controls>" + middle(page[0]) + onward(
        f'<control type="group"><control type="group"><width>1920</width>{label}</control>{shelf("<right>0</right>")}</control>') + "</controls></window>")
    check("a row of cards goes on to the edge, and what is beside it keeps its place", flat(given) == flat(asked), flat(given))
    given = of(shelf("<width>1700</width>"))["Home.xml"]
    check("a row that ends in the page stays in it", flat(given) == flat(xml(f"<window><controls>{middle(shelf('<width>1700</width>'))}</controls></window>")),
          flat(given))
    files = made('<control type="group"><control type="grouplist"><include>Rows</include><include content="Row">' + shelf("<right>0</right>") +
                 '</include></control><include>WidgetScrollbar</include><include>HadesHomeTop</include></control>',
                 '<include name="Rows"><left>0</left><width>1920</width></include>'
                 '<include name="Row"><definition><control type="group"><height>66</height></control><nested/></definition></include>'
                 '<include name="WidgetScrollbar"><control type="group"><right>0</right><width>60</width></control></include>'
                 '<include name="HadesHomeTop"><control type="image"><left>0</left><width>1920</width></control></include>')
    given = flat(files["Home.xml"])
    check("the rows that a list of groups is given go on with it", "50%" in given and "1920" not in given, given)
    given = flat(files["Includes.xml"])
    check("a list of groups is as wide as its rows, and a heading as the page", within(
        '<include name="Rows"><left>0</left><right>0</right></include><include name="Row"><definition><control type="group"><height>66</height>'
        "<width>1920</width></control><nested/></definition></include>") in given, given)
    check("what is over the rows goes from edge to edge, and what they are moved with is at the edge", within(
        '<include name="WidgetScrollbar"><control type="group"><right>0</right><width>60</width></control></include>'
        '<include name="HadesHomeTop"><control type="image"><left>-1920</left><right>0</right></control></include>') in given, given)
    fails("a row that is cut where the page ends", lambda: of(
        '<control type="group"><include>MediaMenuCommon</include><control type="group"><centerleft>50%</centerleft><width>1920</width>' +
        shelf("<right>0</right>") + "</control></control>"), "a row of cards")


def the_texts():
    text = ('msgctxt "#31001"\nmsgid "One"\nmsgstr "Uno"\n\n# a note\nmsgctxt "#31002"\nmsgid ""\n"Two "\n"lines"\nmsgstr ""\n"Dos "\n"líneas"\n\n'
            'msgctxt "#60001"\nmsgid "Ours"\nmsgstr "Nuestro"\n')
    read = words.catalog(text)
    check("a catalogue", read == {31001: ("One", "Uno"), 31002: ("Two lines", "Dos líneas"), 60001: ("Ours", "Nuestro")}, read)

    def files():
        return {"a.xml": xml('<window><label>$LOCALIZE[31001] $LOCALIZE[60001] $LOCALIZE[10]</label>'
                             '<onclick>Skin.SelectBool(60001, 31002|a, 60001|b)</onclick></window>')}
    english = {number: (one[0], "") for number, one in read.items()}
    skin = {"en_gb": {31001: english[31001], 31002: english[31002]}, "es_es": {31001: read[31001], 31002: ("Two rows", "Dos filas")}}
    core = {"en_gb": {60001: english[60001], 10: ("Ten", "")}, "es_es": {60001: read[60001]}}
    of = files()
    out, change = words.texts(of, skin, core, {10: ("Ten", "")}, "A skin")
    new = change.get(60001)
    check("a text that is only of Kodi in Hades has a number of the skin", new in words.SKIN and new not in (31001, 31002), change)
    check("and it is asked for by it", f"$LOCALIZE[31001] $LOCALIZE[{new}] $LOCALIZE[10]" in ET.tostring(of["a.xml"], "unicode") and
          f"Skin.SelectBool({new}, 31002|a, {new}|b)" in ET.tostring(of["a.xml"], "unicode"), ET.tostring(of["a.xml"]))
    spanish = words.catalog(out["es_es"])
    check("with its translation", spanish.get(new) == ("Ours", "Nuestro"), spanish)
    check("a translation of what it said before is left out", spanish.get(31002) == ("Two lines", ""), spanish)
    check("what Kodi has is not carried", 10 not in spanish, spanish)
    asked = words.numbers_of({"a.xml": xml('<window><viewtype label="31001">list</viewtype><label fallback="10">$INFO[x]</label><label2>31002</label2></window>')})
    check("a text that is asked for by its number alone", set(asked) == {31001, 31002, 10}, asked)
    fails("a text that nobody has", lambda: words.texts({"a.xml": xml("<window><label>$LOCALIZE[999]</label></window>")}, skin, core, {}, ""), "nobody")


def the_names():
    """A name of a menu is whole in every language: each letter here is as wide as half of its size"""
    letters = names.Letters(SimpleNamespace(cmap={ord(one): 1 for one in "abcdefgh "}, wide=[0, 50], em=100),
                            SimpleNamespace(cmap={ord("Z"): 1}, wide=[0, 100], em=100))
    check("a letter that the first font does not have is as wide as in the next", letters.width("aZ", 20) == 30, letters.width("aZ", 20))
    # (a place of 100 holds 6 letters as they are, and 7 of the small ones)
    ways = {name: letters.goes(name, 100) for name in ("abcdef", "abcdefg", "abcd efgh", "abc def abc def", "abc def abc def abc", "abcdefgh", "ab abcdefgh")}
    check("a name that fits is as it is", ways["abcdef"] == "1", ways)
    check("one that does not is smaller, in the lines that it needs", all(ways[name] == "2" for name in ("abcdefg", "abcd efgh", "abc def abc def")), ways)
    check("and one that would be cut in them too moves", all(ways[name] == "3" for name in ("abc def abc def abc", "abcdefgh", "ab abcdefgh")), ways)
    called = names.folder_of(["pt", "pt_BR", "no", "ru", "es", "xx"], ["pt_pt", "pt_br", "nb_no", "ru_ru", "es_es", "es_mx"])
    check("the languages of then and of now", called == {"pt": "pt_pt", "pt_BR": "pt_br", "no": "nb_no", "ru": "ru_ru"}, called)

    def label(said, font="HadesMenu", wide="184"):
        return (f'<control type="label"><width>{wide}</width><height>60</height><font>{font}</font><label>$INFO[ListItem.Label]</label>'
                f'<scroll>true</scroll><visible>One</visible><fits>{said}</fits></control>')
    high = SimpleNamespace(whole=lambda height, name: {60: 50, 76: 72}[height])
    row = label("$PARAM[fits]", "HadesTab", "$PARAM[width]").replace("<height>60</height>", "<top>0</top><bottom>0</bottom>")
    menu = {"a.xml": xml(f"<window>{label('true')}{row}</window>"), "b.xml": xml('<includes><constant name="list_item_height">76</constant></includes>')}
    count = names.written(menu, high)
    three = menu["a.xml"].findall("control")
    seen = [(one.get("type"), one.findtext("font"), one.findtext("scroll"), one.findall("visible")[-1].text) for one in three[:3]]
    one, other = "String.IsEqual(ListItem.Property(name184),1)", "String.IsEqual(ListItem.Property(name184),3)"
    check("each name of a menu can go in the three ways", count == 2 and seen == [
        ("label", "HadesMenu", "true", one), ("textbox", "HadesMenuSmall", None, f"![{one} | {other}]"), ("label", "HadesMenuSmall", "true", other)], seen)
    check("and asks for what it asked for before", all(at.find("visible").text == "One" and at.findtext("width") == "184" for at in three[:3]))
    boxes = [(one.findtext("top"), one.findtext("height"), one.find("bottom")) for one in menu["a.xml"].iter("control") if one.get("type") == "textbox"]
    check("its box ends in a whole line, in the middle of its place", boxes == [("5", "50", None), ("2", "72", None)] and three[0].findtext("height") == "60", boxes)
    row = f"String.IsEqual(ListItem.Property(name{names.ROW}),1)"
    check("a row of a list that is not a menu is as it was", three[3].findall("visible")[-1].text == f"!$PARAM[fits] | {row}" and
          three[4].get("type") == "group" and three[4].findtext("visible") == "$PARAM[fits]" and len(three[4].findall("control")) == 2,
          [ET.tostring(at) for at in three[3:]])
    check("nothing asks Kodi for what it does not read", not list(menu["a.xml"].iter("fits")))
    fails("a name in letters that are not of a menu", lambda: names.written({"a.xml": xml(f"<window>{label('true', 'font13')}</window>")}, high), "not a name of a menu")


def the_weights():
    """The letters of a weight are the ones that FreeType draws for it from the variable font"""
    jost = (Path(sys.argv[1]).resolve().parents[1] / "packages/mediacenter/kodi/brand/src/Jost-VariableFont_wght.ttf").read_bytes()
    codes = [code for code in sorted(font.Font(jost).cmap) if not 0x370 <= code < 0x400]  # (Greek is of Noto Sans)

    def draws(data, size=600):
        return ImageFont.truetype(io.BytesIO(data), size, layout_engine=ImageFont.Layout.BASIC)

    def ink(of, code):
        image = Image.new("L", (1200, 1000))
        ImageDraw.Draw(image).text((200, 100), chr(code), font=of, fill=255)
        return image
    regular = draws(jost)
    for weight in font.WEIGHTS:
        ours, asked = draws(font.join(jost, jost, weight)), draws(jost)
        asked.set_variation_by_axes([weight])
        wide = {chr(code) for code in codes if abs(ours.getlength(chr(code)) - asked.getlength(chr(code))) > 1}
        check(f"every letter is as wide as it is at {weight}", not wide, sorted(wide)[:9])
        other, plain = {}, 0
        for code in map(ord, "AagRtQ&8%@\u00df\u00f1\u0167\u00d8\u0142\u017e\u0151"):
            image = ink(asked, code)
            of = sum(level * many for level, many in enumerate(image.histogram()))
            off, far = (sum(level * many for level, many in enumerate(ImageChops.difference(image, ink(one, code)).histogram())) / of
                        for one in (ours, regular))
            plain += far > .05
            if off > .01:
                other[chr(code)] = round(off, 3)
        check(f"and drawn as it is at {weight}", not other, other)
        check(f"which is {'the regular one' if weight == 400 else 'not the regular one'}", plain == (0 if weight == 400 else 17), plain)


def the_lines():
    """A box of text is as high as the whole lines that it had room for (here a line is 1.5 times its size)"""
    fonts = xml('<fonts><fontset id="Default"><font><name>f</name><size>20</size></font>'
                '<font><name>g</name><size>20</size><linespacing>1.2</linespacing></font></fontset></fonts>')

    def box(inside, of="f", mark="<wholelines>true</wholelines>"):
        return f'<control type="textbox">{inside}<font>{of}</font>{mark}</control>'

    def after(**given):
        files = {f"{name}.xml": xml(text) for name, text in given.items()}
        lines.whole(files, fonts, 1.5)
        return {name[:-4]: flat(root) for name, root in files.items()}
    for name, had, asked, of, more in (("a text ends in a whole line", 80, 60, "f", ""), ("with the lines of its font", 80, 72, "g", ""),
                                       ("a line with room for its letters is whole", 87, 87, "f", ""), ("there is always one", 20, 20, "f", "")):
        given = after(Home=f"<window>{box(f'<top>10</top><height>{had}</height>', of)}</window>")["Home"]
        check(name, given == flat(xml(f"<window>{box(f'<top>10</top><height>{asked}</height>', of, '')}</window>")), given)
    for where, top in (("center", 20), ("bottom", 30)):
        given = after(Home=f"<window>{box(f'<top>10</top><height>80</height><aligny>{where}</aligny>')}</window>")["Home"]
        check(f"a text at the {where} stays there", f"<top>{top}</top><height>60</height>" in given, given)
    grows = "<height>auto</height>"
    check("a box that grows with its text is left", after(Home=f"<window>{box(grows)}</window>")["Home"] == f"<window>{flat(xml(box(grows, mark='')))}</window>")
    plain = f"<window>{box('<height>80</height>', mark='')}</window>"
    check("and one that did not ask for it", after(Home=plain)["Home"] == flat(xml(plain)))
    within = ('<includes><include name="Text"><param name="high">80</param><definition>' + box("<height>$PARAM[high]</height>") + '</definition></include>'
              '<include name="Page"><param name="of">100</param><definition><include content="Text"><param name="high" value="$PARAM[of]"/></include>'
              '</definition></include></includes>')
    given = after(Includes=within, Home='<window><include content="Text"><param name="high" value="70"/></include>'
                                        '<include content="Page"><param name="of" value="125"/></include></window>')
    check("a height that an include is given", '"high"value="60"' in given["Home"] and '"of"value="120"' in given["Home"], given["Home"])
    check("and the one that it has when it is given none", '"high">60<' in given["Includes"] and '"of">90<' in given["Includes"], given["Includes"])
    call = '<include content="Text"><param name="high" value="$PARAM[of]"/></include>'
    try:
        given = after(Includes=within.replace(call, call * 2))["Includes"]
    except ValueError as wrong:
        given = str(wrong)
    check("one that has it in two places gives it to both", '"of">90<' in given, given)
    fails("and not one that uses it for something else too", lambda: after(Includes=within.replace(call, call + "<top>$PARAM[of]</top>")), "something else")
    other = within.replace("<definition><control", "<definition><top>$PARAM[high]</top><control")
    fails("a height that is of something else too", lambda: after(Includes=other), "something else")


GROUPS = {"weights": the_weights, "conditions": the_conditions, "movement": the_movement, "prune": the_rest_goes, "windows": the_windows, "wide": the_middle, "lines": the_lines, "texts": the_texts, "names": the_names}
for group in GROUPS:
    if sys.argv[2] in (group, "all"):
        GROUPS[group]()
print(f"{'FAILED' if wrong else 'PASSED'}: {wrong} failed of {done}")
sys.exit(1 if wrong else 0)
