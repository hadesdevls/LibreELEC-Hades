#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The way of the focus in the pages of the player information, as Kodi moves it.

usage: focus_check.py <dialog.xml> [<includes.xml> [<variables.xml>]]

The dialog is the one of a skin (with the includes of its rows) or the generated one (system/hades). The rules are
those of CGUIWindow::OnMove() and CGUIControlGroup::GetFirstFocusableControl(): every action of a direction whose
condition holds runs, then the first number is followed; a control that cannot have the focus hands on to what is next
to it in the same direction, and its actions run too. In many states of what the panel shows (each condition true or
false by a fixed draw), from every control that can have the focus:

  - no move closes the panel but: up from a tab; and down from the button of the output (not from "?", where who goes
    down through the rows ends);
  - "?" is there on every page; up from it goes to a card or a row where the page shows one, else to a tab;
  - down through the rows of a column passes by every one of them that is shown and ends at "?"; up ends at the tab of
    the page; left and right stay in the rows;
  - "?" can be reached from the tab of the page with down, or with right from the button of the output; and every
    button that is shown, with down alone or, from "?", with left;
  - every term that a row sets has its words (HadesTermVar), and every one of those words but the help has its row.
"""

import random
import re
import sys
import xml.etree.ElementTree as ET

LIVE_TV, HELP, OUTPUT, TABS = "5551", "5600", "5561", "5550"
STATES = 400
fails = []


def fail(message):
    if message not in fails and len(fails) < 40:
        fails.append(message)


def parse(path):
    return ET.parse(path).getroot()


INCLUDES = {}


def expand(parent):
    out = []
    for c in list(parent):
        if c.tag != "include":
            expand(c)
            out.append(c)
            continue
        if (c.get("condition") or "true").strip() == "false":
            continue
        d = INCLUDES.get(c.get("content"))
        if d is None:
            continue  # (one of the skin's own: nothing of these pages)
        params = {p.get("name"): p.get("value") or p.text or "" for p in d.findall("param")}
        params.update({p.get("name"): p.get("value") or p.text or "" for p in c.findall("param")})
        body = ET.fromstring(re.sub(r"\$PARAM\[(\w+)\]", lambda m: params.get(m.group(1), "").replace("&", "&amp;")
                                    .replace("<", "&lt;").replace('"', "&quot;"),
                                    ET.tostring(d.find("definition"), encoding="unicode")))
        expand(body)
        out.extend(body)
    parent[:] = out


# ---- conditions
ATOM = re.compile(r"[A-Za-z][\w.]*(?:\((?:[^()]|\([^()]*\))*\))?")


class State:
    """What the panel shows: the page, and a draw of everything else"""

    def __init__(self, seed, page):
        self.draw, self.page, self.known, self.running = random.Random(seed), page, {}, set()
        self.retained = ()
        self.share = self.draw.choice((0.1, 0.5, 0.9, 1.0))  # (how much of it is there)

    def drawn(self, key):
        if key not in self.known:
            self.known[key] = self.draw.random() < self.share
        return self.known[key]

    def atom(self, a):
        m = re.fullmatch(r"String\.IsEqual\((.*),([^,]*)\)", a)
        if m and re.search(r"PlayerInfoDialogFocus|HadesPlayerInfoPage", m.group(1)):
            return m.group(2).strip() == self.page
        if re.fullmatch(r"String\.IsEmpty\(.*(PlayerInfoDialogFocus|HadesPlayerInfoPage)\)\)", a):
            return False
        m = re.fullmatch(r"String\.IsEmpty\((.*)\)", a)
        if m:
            return not self.drawn(m.group(1))
        m = re.fullmatch(r"Control\.IsVisible\((\d+)\)", a)
        if m:
            # (the control's own condition, not that of the groups it is in: CGUIControl::IsVisible())
            if m.group(1) in self.retained:
                return True
            c = IDS.get(m.group(1))
            return c is not None and own_visible(c, self)
        if a in ("true", "false"):
            return a == "true"
        if a == "Player.HasVideo":
            return True
        if a == "VideoPlayer.Content(livetv)":
            return self.page == LIVE_TV or self.drawn(a)
        return self.drawn(a)

    def holds(self, condition):
        if not condition or not condition.strip():
            return True
        text = ATOM.sub(lambda m: " True " if self.atom(m.group(0)) else " False ", condition)
        text = text.replace("!", " not ").replace("+", " and ").replace("|", " or ").replace("[", "(").replace("]", ")")
        return eval(text.strip(), {"__builtins__": {}})


def own_visible(c, state):
    return all(state.holds(v.text) for v in c.findall("visible"))


def visible(c, state):
    while c is not None:
        if c.tag == "control" and not own_visible(c, state):
            return False
        c = PARENT.get(c)
    return True


def focusable(c, state):
    if c.get("type") in ("group", "grouplist"):
        return own_visible(c, state) and any(focusable(k, state) for k in c.findall("control"))
    return c.get("type") in ("button", "togglebutton") and own_visible(c, state)


def find(parent, number, state):
    """CGUIControlGroup::GetFirstFocusableControl()"""
    for c in parent.findall("control"):
        if c.get("type") in ("group", "grouplist") and focusable(c, state):
            if number and c.get("id") == number:
                return c
            inside = find(c, number, state)
            if inside is not None:
                return inside
        if (not number or c.get("id") == number) and focusable(c, state):
            return c
    return None


def actions(c, direction):
    """The actions of a control in a direction: a child of a list takes the list's across it"""
    own = c.findall(direction)
    parent = PARENT.get(c)
    if not own and parent is not None and parent.get("type") == "grouplist":
        across = ("onup", "ondown") if (parent.findtext("orientation") or "").strip() == "horizontal" else \
            ("onleft", "onright")
        if direction in across:
            return parent.findall(direction)
    return own


def move(c, direction, state):
    """-> (the control that has the focus after it, or None, what ran)"""
    ran, seen, number = [], [], c.get("id")
    while c is not None:
        seen.append(number)
        number = None
        for a in actions(c, direction):
            if state.holds(a.get("condition")):
                words = (a.text or "").strip()
                if re.fullmatch(r"\d+", words):
                    number = number or words
                else:
                    ran.append(words)
        if number in (None, "0") or number in seen:
            return None, ran
        target = find(CONTROLS, number, state)
        if target is not None:
            while target.get("type") in ("group", "grouplist"):
                target = find(target, None, state)
            return target, ran
        c = IDS.get(number)
        if c is None:
            fail("%s leads to %s, which is not there" % (seen[-1], number))
    return None, ran


def check_page_changes(tabs):
    # A hidden group stops processing its children. Control.IsVisible can
    # still see their last local flags, even though focus cannot enter it.
    playback = "5554"
    controls = ("5701", "5703", "5702")
    prior = State(0, playback)
    held = {i for i in controls if visible(IDS[i], prior)}
    if len(held) != len(controls):
        fail("Playback did not show its three buttons before changing tabs")
        return
    checked = 0
    for page in tabs:
        for mask in range(8):
            state = State(mask, page)
            state.known.update({
                "Window(Home).Property(hades.fix.name)": bool(mask & 1),
                "Player.Process(videodvoutputchoice)": bool(mask & 2),
                "Window(Home).Property(hades.video.upscaler)": bool(mask & 4),
                "Window(Home).Property(hades.pic.changed)": bool(mask & 4),
                "VideoPlayer.Content(livetv)": page == LIVE_TV,
                "String.IsEqual(VideoPlayer.HdrType,dolbyvision)": page == "5555",
                "Window(Home).Property(hades.dv.transport)": page == "5555",
            })
            if not visible(IDS[page], state):
                fail(f"tab {page} unavailable after Playback, mask {mask}")
                continue
            if page != playback:
                state.retained = held
            order = [page]
            order.extend(i for i in ("5564", "5562", "5563", "5565", *controls, OUTPUT)
                         if visible(IDS[i], state))
            if order[-1] != OUTPUT:
                order.append(HELP)
            for start, end in zip(order, order[1:]):
                for source, direction, goal in ((start, "ondown", end), (end, "onup", start)):
                    if source == HELP:
                        continue  # Help goes up through the rows.
                    target, ran = move(IDS[source], direction, state)
                    actual = target.get("id") if target is not None else None
                    if actual != goal or ran:
                        fail(f"after Playback on {page}, {direction} from {source}: "
                             f"expected {goal}, got {actual}, actions {ran}")
                    checked += 1
    print(f"focus after Playback: {checked} moves")
    if not checked or playback not in tabs or "5557" not in tabs:
        fail("missing tab changes for Playback or Video")


def main():
    global CONTROLS, IDS, PARENT
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    window = parse(sys.argv[1])
    if len(sys.argv) > 2:
        INCLUDES.update({i.get("name"): i for i in parse(sys.argv[2]).iter("include") if i.get("name")})
        expand(window)
    CONTROLS = window.find("controls")
    PARENT = {c: p for p in window.iter() for c in p}
    IDS = {}
    for c in window.iter("control"):
        if c.get("id"):
            if c.get("id") in IDS:
                fail("two controls have the id %s" % c.get("id"))
            IDS[c.get("id")] = c
    rows = {i: c for i, c in IDS.items() if 5801 <= int(i) <= 5999}
    if not rows or HELP not in IDS or TABS not in IDS:
        fail('there is no "?", no tabs, or no row with a term')
        return 0
    tabs = [t.get("id") for t in IDS[TABS].findall("control")]
    check_page_changes(tabs)
    moves = 0
    for number in range(STATES):
        page = tabs[number % len(tabs)]
        state = State(number, page)
        tab = IDS[page]
        if not visible(tab, state):
            continue
        here = "page %s, state %d" % (page, number)
        shown = [i for i, c in rows.items() if visible(c, state)]
        output, help_shown = visible(IDS[OUTPUT], state), visible(IDS[HELP], state)
        if not help_shown:
            fail('%s: "?" is not there' % here)
        # every move from everything that can have the focus: where it goes, and that it closes nothing it should not
        for i, c in IDS.items():
            if c.get("type") not in ("button", "togglebutton") or not visible(c, state) or \
                    (i in tabs and i != page):  # (another tab would be another page)
                continue
            for direction in ("onup", "ondown", "onleft", "onright"):
                target, ran = move(c, direction, state)
                moves += 1
                may = (i in tabs and direction == "onup") or (i == OUTPUT and direction == "ondown")
                closes = "Close" in ran
                if ran and ran != ["Close"]:
                    fail("%s: %s from %s runs %s" % (here, direction, i, ran))
                if closes != may:
                    fail("%s: %s from %s %s the panel" % (here, direction, i, "closes" if closes else "does not close"))
                if closes and target is not None:
                    fail("%s: %s from %s closes the panel and moves to %s" % (here, direction, i, target.get("id")))
                if i in rows:
                    to = target.get("id") if target is not None else None
                    if direction in ("onleft", "onright") and to is not None and to not in rows:
                        fail("%s: %s from the row %s leaves the rows, for %s" % (here, direction, i, to))
                    if direction == "onup" and to != page and to not in rows:
                        fail("%s: up from the row %s goes to %s" % (here, i, to))
                    if direction == "ondown" and to != HELP and to not in rows:
                        fail("%s: down from the row %s goes to %s" % (here, i, to))
        if not help_shown:
            continue
        first, _ = move(IDS[HELP], "onup", state)
        first = first.get("id") if first is not None else None
        if shown and first not in shown:
            fail('%s: up from "?" goes to %s with %d rows shown' % (here, first, len(shown)))
        if not shown and first != page:
            fail('%s: up from "?" goes to %s with no row shown' % (here, first))
        # through the rows: down from the first of each column, and across
        seen, columns = set(), [first] if shown else []
        while columns:
            i = columns.pop()
            if i in seen or i not in rows:
                continue
            seen.add(i)
            for direction in ("onup", "ondown", "onleft", "onright"):
                target, _ = move(IDS[i], direction, state)
                if target is not None:
                    columns.append(target.get("id"))
        if set(shown) - seen:
            fail('%s: rows that "?" does not lead to: %s' % (here, " ".join(sorted(set(shown) - seen))))
        # the buttons: from the tab with down (the panel stays open), and left of "?"
        reached, c = set(), tab
        while c is not None and c.get("id") not in reached:
            reached.add(c.get("id"))
            c, _ = move(c, "ondown", state) if c.get("id") != HELP else (None, None)
        c, _ = move(IDS[OUTPUT], "onright", state) if output else (None, None)
        if HELP not in reached and (c is None or c.get("id") != HELP):
            fail('%s: neither down nor right leads to "?"' % here)
        c, _ = move(IDS[HELP], "onleft", state)
        if c is not None:
            reached.add(c.get("id"))
        wanted = {i for i, c in IDS.items() if c.get("type") == "button" and i not in rows and visible(c, state)}
        if wanted - reached:
            fail("%s: buttons that down does not lead to: %s" % (here, " ".join(sorted(wanted - reached))))
    # the terms and their words
    text = ET.tostring(window, encoding="unicode")
    terms = set(re.findall(r"SetProperty\(HadesPanelTerm,(\w+),Home\)", text))
    if len(sys.argv) > 3 or len(sys.argv) > 2:
        source = parse(sys.argv[3] if len(sys.argv) > 3 else sys.argv[2])
        words = [v for v in source.iter("variable") if v.get("name") == "HadesTermVar"]
        said = set(re.findall(r"HadesPanelTerm\),(\w+)\)", ET.tostring(words[0], encoding="unicode"))) if words else set()
        if LIVE_TV not in IDS:
            said.discard("live")  # (the page of live TV is not in the generated dialog)
        if terms != said:
            fail("terms without words: %s; words without a row: %s" % (" ".join(sorted(terms - said)) or "none",
                                                                      " ".join(sorted(said - terms)) or "none"))
    print("focus: %d rows with one of %d terms, %d buttons, %d moves in %d states" % (
        len(rows), len(terms), sum(1 for i, c in IDS.items() if c.get("type") == "button" and i not in rows), moves, STATES))
    return moves


if __name__ == "__main__":
    main()
    for f in fails:
        print("FAIL:", f)
    print("FOCUS-CHECK " + ("ALL PASSED" if not fails else "FAILED (%d)" % len(fails)))
    sys.exit(1 if fails else 0)
