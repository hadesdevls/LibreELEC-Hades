# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""What plays, from Home: the card beside its button, to pause and to stop with the arrows of a remote. The keys are pressed
here, in each position of the menu and with each kind of player, with the faults that would leave somebody on the way."""

import copy
import itertools
import re
from xml.etree import ElementTree as ET

from check_format import Title, check, include

CARD, KEYS, PAUSE, STOP = "806", ("807", "808"), "807", "808"  # (806 are the keys: the card is WHOLE, and under all of it)
WHOLE, UNDER = "809", "819"
MENU, TOOLS, ENTRY = "9000", "700", "String.IsEqual(Container(9000).ListItem.Property(id),hades)"
LOW, SIDE = "Skin.HasSetting(hades_lower_menu)", "Skin.HasSetting(hades_side_menu)"
HERE = {"Player.HasMedia": True, "Player.PauseEnabled": True, "Player.HasDuration": True}
# what plays, the button that it has in the menu and the keys of its card
PLAYERS = (
    ("a film", {**HERE}, "803", KEYS),
    ("a film in a pause", {**HERE, "Player.Paused": True}, "803", KEYS),
    ("a song", {**HERE, "Player.HasAudio": True}, "803", KEYS),
    ("a channel that cannot wait", {"Player.HasMedia": True}, "803", (STOP,)),
    ("a film in another player", {**HERE, "Player.IsRemote": True}, "805", KEYS),
    ("a song in another player", {**HERE, "Player.IsRemote": True, "Player.HasAudio": True}, "803", KEYS),
)
BACKGROUND = "Window(Videos).Property(PlayingBackgroundMedia)"


class Home(Title):
    """The bar of Home as Kodi reads it in one of its positions, and where each arrow goes"""

    def __init__(self, home, sheets, facts):
        super().__init__(sheets, facts)
        self.sheets = sheets
        header = next(g for g in home.iter("control") if any(c.get("id") == MENU for c in g.findall("control")))
        self.bar = self.expand(copy.deepcopy(header))
        self.parents = {child: parent for parent in self.bar.iter() for child in parent}

    def expand(self, node, given=None):
        for one in node.iter():
            for key, value in (given or {}).items():
                one.text = (one.text or "").replace(f"$PARAM[{key}]", value)
                one.attrib = {name: text.replace(f"$PARAM[{key}]", value) for name, text in one.attrib.items()}
        i = 0
        while i < len(node):
            ref = node[i]
            if ref.tag != "include":
                self.expand(ref)
                i += 1
                continue
            name = ref.get("content") or ref.text.strip()
            made = []
            if ref.get("condition") is None or self.true(ref.get("condition")):
                found = [s.find(f"include[@name='{name}']") for s in self.sheets if s.find(f"include[@name='{name}']") is not None]
                check(len(found) == 1, f"one {name}")
                own = {p.get("name"): p.get("value") or p.text or "" for p in found[0].findall("param")}
                own |= {p.get("name"): p.get("value") or p.text or "" for p in ref.findall("param")}
                body = copy.deepcopy(found[0].find("definition") if found[0].find("definition") is not None else found[0])
                made = [n for n in self.expand(body, own) if n.tag not in ("param", "definition")]
            node[i:i + 1] = made
            i += len(made)
        return node

    def control(self, cid):
        found = self.bar.findall(f".//control[@id='{cid}']")
        check(len(found) == 1, f"one control {cid}")
        return found[0]

    def shown(self, control):
        while control is not None and control is not self.bar:
            if not all(self.true(v.text) for v in control.findall("visible")):
                return False
            control = self.parents.get(control)
        return True

    def focus(self, cid):
        """From here on, with what is only there while this has the focus"""
        for name in [name for name in self.facts if name.startswith("Control")]:
            del self.facts[name]
        self.facts[f"Control.HasFocus({cid})"] = True
        for group, inside in ((CARD, KEYS), (WHOLE, (*KEYS, UNDER)), (TOOLS, ("801", "802", "803", "804", "805"))):
            self.facts[f"ControlGroup({group}).HasFocus"] = cid in inside
        return cid

    def first(self, cid):
        """What gets the focus that is given to this"""
        if cid != CARD:
            return cid
        group = self.control(CARD)
        keys = [c.get("id") for c in group.findall("control") if self.shown(c)]
        default = group.find("defaultcontrol")
        check(keys and default.get("always") == "true", "what a card gives the focus to")
        return default.text if default.text in keys else keys[0]

    def press(self, cid, key):
        """Where the focus is after this key, or what is done"""
        control, group = self.control(cid), self.parents[self.control(cid)]
        along = {"up": "vertical", "down": "vertical", "left": "horizontal", "right": "horizontal"}.get(key)
        if along and group.findtext("orientation") == along:
            beside = [c.get("id") for c in group.findall("control") if self.shown(c)]
            at = beside.index(cid) + (1 if key in ("down", "right") else -1)
            if 0 <= at < len(beside):
                return self.focus(beside[at])
            ways = group.findall(f"on{key}")
        else:
            ways = control.findall(f"on{key}") or (group.findall(f"on{key}") if group.get("type") == "grouplist" else [])
        open_ = [w.text for w in ways if w.get("condition") is None or self.true(w.get("condition"))]
        check(len(open_) == 1, f"one way {key} from {cid}: {open_}")
        return self.focus(self.first(open_[0])) if open_[0].isdigit() else open_[0]


def card_of(view):
    return view.parents[view.control(CARD)]


def check_home_player(home, sheets):
    for cid in (CARD, *KEYS, UNDER, "803", "805"):
        places = [c for sheet in (home, *sheets) for c in sheet.iter("control") if c.get("id") == cid]
        check(len(places) == (1 if cid in (CARD, *KEYS, UNDER) else len(places)) and
              len([c for c in home.iter("control") if c.get("id") == cid]) == (0 if cid in (CARD, *KEYS, UNDER) else 1), f"{cid} is one control")
    # only the button of what plays leads to the card, and only by the arrow that goes towards it
    ways = [(node.get("name"), way.tag) for sheet in (home, *sheets) for node in sheet.iter("include") for way in node.findall("*")
            if way.tag.startswith("on") and (way.text or "") in (CARD, *KEYS)]
    every = [way.text for sheet in (home, *sheets) for way in sheet.iter()
             if way.tag.startswith("on") and re.search(r"\b(80[6789]|819)\b", way.text or "")]
    check(sorted(ways) == [("HadesLowerToCard", "onup"), ("HadesSideToCard", "onright"), ("HadesUpperToCard", "ondown")] and
          sorted(every) == [CARD] * 3 + [f"SetFocus({CARD})"], f"the ways to the card {ways, every}")
    seen = 0
    for (low, side), (called, playing, button, keys) in itertools.product(itertools.product((False, True), repeat=2), PLAYERS):
        what = f"{called}, menu {'low' if low else 'high'} {'at the side' if side else 'across'}"
        view = Home(home, sheets, {LOW: low, SIDE: side, ENTRY: False, **playing})
        towards, away = ("right", "left") if side else (("up", "down") if low else ("down", "up"))
        # from the menu to its button, which is the first of its group, and nothing of the card before that
        view.focus(MENU)
        check(not view.shown(card_of(view)), f"{what}: a card that nobody asked for")
        tools = [c.get("id") for c in view.control(TOOLS).findall("control") if view.shown(c)]
        check(tools == [button, "801", "802", "804"], f"{what}: the buttons {tools}")
        at = view.press(MENU, "down") if side else view.focus(button)
        check(at == button and view.shown(card_of(view)), f"{what}: the card with its button")
        line = [g for g in view.bar.iter("control") if "extendedprogressdialog" in "".join(v.text or "" for v in g.findall("visible"))]
        check(len(line) == 1 and not view.shown(line[0]), f"{what}: the line of what plays, and the card over it")
        # into the card and out of it
        check(view.press(button, towards) == keys[0], f"{what}: into the card")
        check([c.get("id") for c in view.control(CARD).findall("control") if view.shown(c)] == list(keys), f"{what}: its keys")
        check(view.shown(card_of(view)) and view.true("$EXP[HadesMenuOpen]"), f"{what}: it stays, and the drawer with it")
        for one, next_ in zip(keys, keys[1:]):
            check(view.press(one, "right") == next_ and view.press(next_, "left") == one, f"{what}: from key to key")
        content = Home(home, sheets, {LOW: low, SIDE: side, ENTRY: False, **playing}).press(MENU, towards)
        for key in keys:
            view.focus(key)
            check(key != keys[0] and side or view.press(key, away) == button, f"{what}: back to the button")
            check(view.shown(card_of(view)), f"{what}: and the card is still there")
            view.focus(key)
            if side:
                check(view.press(key, "up") == view.press(key, "down") == "noop", f"{what}: nothing over or under them")
                check(key != keys[-1] or view.press(key, "right") == content, f"{what}: on to the content")
            else:
                check(view.press(key, towards) == content, f"{what}: on to the content")
        if not side:
            check(view.press(keys[0], "left") == view.press(keys[-1], "right") == "noop", f"{what}: nothing beside them")
        check(view.press(keys[0], "back") == "805", f"{what}: back")
        # what the keys do, and say. Stop takes the card with it, so the focus is in the menu before
        pause, stop = view.control(PAUSE), view.control(STOP)
        check([c.text for c in pause.findall("onclick")] == ["PlayerControl(Play)"] and
              [c.text for c in stop.findall("onclick")] == [f"SetFocus({MENU})", "Stop"], "what they do")
        check([pause.findtext(f"textureradio{state}{focus}") for state in ("off", "on") for focus in ("focus", "nofocus")] ==
              ["hades/pause.png"] * 2 + ["hades/play.png"] * 2 and
              view.true(pause.findtext("selected")) == bool(playing.get("Player.Paused")), f"{what}: the picture of the key")
        for key, name in ((PAUSE, "13404" if playing.get("Player.Paused") else "67152"), (STOP, "67819")):
            view.focus(key)
            said = next(v.text for v in view.variables["HadesPlayerKeyVar"] if v.get("condition") is None or view.true(v.get("condition")))
            check(said == f"$LOCALIZE[{name}]", f"{what}: the name of {key}")
        # a pointer that goes over the card does not get to what is under it, and what has the focus then are the keys
        under, whole = view.control(UNDER), card_of(view)
        view.focus(UNDER)
        check(whole.get("id") == WHOLE and view.shown(whole) and [c.text for c in under.findall("onfocus")] == [f"SetFocus({CARD})"] and
              [c.text for c in under.findall("onclick")] == ["noop"] and
              [whole.findtext(tag) for tag in ("width", "height")] == [under.findtext(tag) for tag in ("width", "height")] and
              list(whole).index(under) < list(whole).index(view.control(CARD)), f"{what}: a pointer over the card")
        view.focus(keys[0])
        room(view, low, side, what)
        # with the film of a background there is nothing to stop: the arrows are those of before the card
        plain = Home(home, sheets, {LOW: low, SIDE: side, ENTRY: False, **playing, BACKGROUND: "true"})
        plain.focus(button)
        check(not plain.shown(card_of(plain)) and plain.press(button, towards) == MENU, f"{what}: no card for a background")
        seen += 1
    return seen


def room(view, low, side, what):
    """The card has its own place: on the screen, clear of the bar or the drawer, and nothing of it over the rest of it"""
    def size(node, *tags):
        return [int(node.findtext(tag, "0")) for tag in tags]

    card = card_of(view)
    wide, high, top = size(card, "width", "height", "top")
    left = size(card, "left")[0] if side else 1920 - size(card, "right")[0] - wide
    top += 908 if low else 0
    check(left >= (380 if side else 380 + 980 - 640) and left + wide <= 1920 - 92 and top >= 30 and top + high <= 1080 - 90, f"{what}: on the screen")
    if not side:
        tools = view.control(TOOLS)
        bar = (908 if low else 0) + size(tools, "top")[0]
        check(top + high <= bar - 10 if low else top >= bar + size(tools, "height")[0] + 10, f"{what}: clear of the bar")
    boxes = []
    for node in card.findall("control"):
        x, y, w, h = size(node, "left", "top", "width", "height")
        if node.get("type") == "group":
            continue
        check(x + w <= wide and y + h <= high, f"{what}: inside the card")
        if view.shown(node) and w and (w, h) != (wide, high):  # (not the shadow, nor the sheet)
            boxes.append((x, y, x + w, y + h))
    check(len(boxes) == 5 and all(a[2] <= b[0] or b[2] <= a[0] or a[3] <= b[1] or b[3] <= a[1] for a, b in itertools.combinations(boxes, 2)),
          f"{what}: nothing over anything {boxes}")
    keys = view.control(CARD)
    used = sum(size(k, "width")[0] for k in keys.findall("control")) + size(keys, "itemgap")[0]
    check(used == size(keys, "width")[0], f"{what}: room for the keys")


def exercise_home_player(skin):
    sheets = [ET.parse(path).getroot() for path in sorted((skin / "xml").glob("*.xml")) if path.name.startswith(("Includes", "Variables"))]
    home = ET.parse(skin / "xml/Home.xml").getroot()
    seen = check_home_player(home, sheets)

    def named(root, name):
        return root.find(f"include[@name='{name}']")

    def text(path, value):
        def fault(root):
            root.find(path).text = value
        return fault

    def gone(path, tag):
        def fault(root):
            owner = root.find(path)
            owner.remove(owner.find(tag))
        return fault

    def turned(root):
        stop = root.find(".//control[@id='808']")
        first, last = stop.findall("onclick")
        first.text, last.text = last.text, first.text

    card = "include[@name='HadesPlayerCard']"
    faults = (
        ("a pause where there is none", text(".//control[@id='807']/visible", "Player.HasMedia")),
        ("a key with no way on from a pause", text(".//control[@id='807']/selected", "Player.Forwarding")),
        ("a stop that loses the focus", turned),
        ("a stop that nothing says", text("variable[@name='HadesPlayerKeyVar']/value[1]", "$LOCALIZE[67152]")),
        ("a card that closes when somebody is in it", text("expression[@name='HadesPlayerOpen']", "Control.HasFocus(803) | Control.HasFocus(805)")),
        ("a card over all of Home", text("expression[@name='HadesPlayerOpen']", "Player.HasMedia")),
        ("a card for a background", text("expression[@name='HadesPlayerKnown']", "Player.HasMedia")),
        ("a pointer that goes through it", lambda root: root.find(card).remove(root.find(f"{card}/control[@id='819']"))),
        ("and one that closes it", text("expression[@name='HadesPlayerOpen']", "[$EXP[HadesPlayerKnown]] + [Control.HasFocus(803) | Control.HasFocus(805) | ControlGroup(806).HasFocus]")),
        ("a drawer that closes behind it", text("expression[@name='HadesMenuOpen']", "Control.HasFocus(9000) | ControlGroup(700).HasFocus")),
        ("no way back to the button of a remote player", gone("include[@name='HadesUpperKeys']", "onup[2]")),
        ("the button of the other player", text("include[@name='HadesSideKeys']/onleft[1]", "805")),
        ("a way out at the side", text("include[@name='HadesAcrossKeys']/onright", "9000")),
        ("the way to the card, in the way to the content", text("include[@name='HadesSideContent']/onright[1]", "806")),
        ("nothing under the card", gone("include[@name='HadesUpperKeys']", "include")),
        ("the number of another", lambda root: root.find(".//control[@id='808']").set("id", "807")),
        ("the bar under the card", text("include[@name='HadesUpperCardTop']/top", "60")),
        ("the drawer under the card", text("include[@name='HadesSideCard']/left", "300")),
        ("a name over the keys", text(f"{card}/control[last()]/left", "300")),
        ("keys with no room", text(f"{card}/control[@id='806']/width", "120")),
        ("a card whose focus is the last one that it had", lambda root: root.find(".//control[@id='806']/defaultcontrol").attrib.clear()),
        ("a menu with no button for a song elsewhere", None),
    )
    for called, fault in faults:
        other, broken = home, list(sheets)
        if fault is None:
            other = copy.deepcopy(home)
            other.find(".//control[@id='803']/visible").text = "Player.HasMedia + !Player.IsRemote"
        else:
            at = next(i for i, sheet in enumerate(sheets) if named(sheet, "HadesPlayerCard") is not None)
            broken[at] = copy.deepcopy(sheets[at])
            fault(broken[at])
        try:
            check_home_player(other, broken)
        except AssertionError:
            continue
        raise AssertionError(f"a fault was not found: {called}")
    print(f"OK what plays, from Home: {seen} menus and players, {len(faults)} negative controls")
