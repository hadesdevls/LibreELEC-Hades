# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""What the first page of Home says of the title that is chosen, once for each of its lists."""
import copy
from xml.etree import ElementTree as ET

OF = "Container(28210)"


def renamed(node, old, new):
    for one in node.iter():
        if one.text:
            one.text = one.text.replace(OF, new[1]).replace(old, new[0])
        for key, value in one.attrib.items():
            one.set(key, value.replace(OF, new[1]).replace(old, new[0]))
    return node


def rows_of(page):
    out = []
    for call in page.iter("include"):
        if call.get("content") not in ("HadesFirstRow", "HadesFirstOwn"):
            continue
        given = {one.get("name"): one.get("value") for one in call.findall("param")}
        shown = given.get("shown") or f"!String.IsEmpty(Skin.String({given['own']}.path))"
        out.append((given["list_id"], given["name"], shown))
    return out


def rows(files, where):
    home = files[where]
    page = next(one for one in home.findall("include") if one.get("name") == "HadesFirstPage")
    lists = rows_of(page)
    models = []
    for root in files.values():
        for node in [one for one in root if one.tag in ("expression", "variable")]:
            if node.get("name", "").startswith("HadesFirst") and OF in ET.tostring(node, "unicode"):
                models.append(node)
                root.remove(node)
    if len(models) < 10 or len(lists) < 5:
        raise ValueError("what the first page of Home says of a title is no longer where it was")

    def expression(name, text):
        ET.SubElement(home, "expression", name=name).text = text
    is_one = "String.IsEqual(Window(home).Property(HadesRow),{})"
    for list_id, name, shown in lists:
        for node in models:
            home.append(renamed(copy.deepcopy(node), "HadesFirst", (name, f"Container({list_id})")))
        expression(f"{name}Has", f"[{shown}] + Integer.IsGreater(Container({list_id}).NumItems,0)")
        # (Kodi gives a list what it asked for only while the list is there)
        expression(f"{name}There", f"[{shown}] + [Integer.IsGreater(Container({list_id}).NumItems,0) | "
                                   f"Container({list_id}).IsUpdating]")
    # whether another list comes after it: what is left free under a list is not left free under the last one
    for place, (_, name, _) in enumerate(lists):
        expression(f"{name}More", " | ".join(f"[$EXP[{after}There]]" for _, after, _ in lists[place + 1:]) or "false")
    # that of the list that had the focus last; if there is none, or it has nothing any more, the first with something
    asked = " | ".join(f"[{is_one.format(one)} + [$EXP[{name}Has]]]" for one, name, _ in lists)
    expression("HadesFirstAsked", asked)
    before = "![$EXP[HadesFirstAsked]]"
    for list_id, name, _ in lists:
        expression(f"{name}Now", f"[$EXP[{name}Has]] + [{is_one.format(list_id)} | [{before}]]")
        before += f" + ![$EXP[{name}Has]]"
    expression("HadesFirstRows", " | ".join(f"[$EXP[{name}Has]]" for _, name, _ in lists))
    # (a list that is not there says that it is being updated for as long as nobody shows it: what counts is each `There`)
    expression("HadesFirstNothing", " + ".join(f"![$EXP[{name}There]]" for _, name, _ in lists))
    scene = ET.SubElement(home, "variable", name="HadesSceneVar")
    seen = []
    for list_id, name, _ in lists:
        for art in ("fanart", "tvshow.fanart", "landscape"):
            value = ET.SubElement(scene, "value",
                                  condition=f"[$EXP[{name}Now]] + [$EXP[{name}Fanart]] + "
                                            f"!String.IsEmpty(Container({list_id}).ListItem.Art({art}))")
            value.text = f"$INFO[Container({list_id}).ListItem.Art({art})]"
        seen.append(f"[[$EXP[{name}Now]] + [$EXP[{name}Fanart]]]")
    ET.SubElement(scene, "value")
    expression("HadesSceneFanart", " | ".join(seen))
    heroes = ET.SubElement(home, "include", name="HadesFirstHeroes")
    for list_id, name, _ in lists:
        call = ET.SubElement(heroes, "include", content="HadesFirstHero")
        ET.SubElement(call, "param", name="list_id", value=list_id)
        ET.SubElement(call, "param", name="name", value=name)
