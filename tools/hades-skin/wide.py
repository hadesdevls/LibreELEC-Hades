# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Screens that are wider than 16:9.

Kodi in LibreELEC Hades opens its pages to the width of the screen while it loads them. Here a page keeps its width and
goes to the middle; what is behind it takes the whole screen, the menu at the side of a list stays at the edge that it
comes from, and a row of cards that goes on past the edge begins where the page does and goes on to the edge of the screen.
On a screen of 16:9 nothing moves: the middle 1920 of 1920 is all of it.
"""
from xml.etree import ElementTree as ET

APART = {"HiddenObject", "MediaMenuCommon"}  # what a control is like: not shown, or that it comes from an edge of the screen
EDGE = {"MediaMenuMouseOverlay"}  # a control at an edge of the screen
ROWS = {"list", "panel", "fixedlist", "wraplist"}
BESIDE = {"WidgetScrollbar", "HadesHomeTop"}  # what goes to the edge of the screen with the rows that it is of
PICTURES = {"image", "multiimage", "visualisation", "videowindow"}
# where the places are those of the screen, or are given by Kodi
LEFT = {"Pointer.xml", "DialogContextMenu.xml", "DialogNotification.xml"}
PLACE = ("left", "right", "centerleft", "width")


class Wide:
    def __init__(self, files):
        self.files, self.made, self.done, self.split, self.opened = files, 0, set(), set(), set()
        self.definitions = {}
        for root in files.values():
            for node in root.findall("include"):
                if node.get("name"):
                    self.definitions.setdefault(node.get("name"), []).append(node)

    @staticmethod
    def name(node):
        return node.get("content") or (node.text or "").strip()

    def bodies(self, name):
        for node in self.definitions.get(name, ()):
            yield node if node.find("definition") is None else node.find("definition")

    def draws(self, node):
        """Whether it is a control, or an include that has some: the others are what a control is like"""
        return node.tag == "control" or (node.tag == "include" and any(
            self.draws(one) for body in self.bodies(self.name(node)) for one in body))

    def given(self, node):
        """The includes that say what this control is like"""
        return {self.name(one) for one in node.findall("include") if self.name(one) in APART}

    def place(self, node):
        return {tag: (node.findtext(tag) or "").strip() for tag in PLACE}

    def holders(self, node):
        """Where the place of a control is said: in it, or in an include that it asks for"""
        yield node
        for one in node.findall("include"):
            for body in self.bodies(self.name(one)):
                yield from self.holders(body)

    def goes_on(self, node):
        """Whether it goes to the right edge of the page"""
        at = {tag: next((one.findtext(tag).strip() for one in self.holders(node) if one.findtext(tag)), "") for tag in PLACE}
        if at["right"] or not at["width"].isdigit():
            return at["right"] == "0" and not at["width"]
        return at["left"].isdigit() and int(at["left"]) + int(at["width"]) == 1920

    def opens(self, node, seen=()):
        """Whether it is a row of cards that goes on past the edge, or has one and nothing in it says where the edge is"""
        if node.tag == "include":
            name = self.name(node)
            return name in BESIDE or name not in seen and any(  # (what is given to it is drawn beside what it has)
                self.draws(one) and self.opens(one, (*seen, name)) for body in (node, *self.bodies(name)) for one in body)
        if node.get("type") in ROWS:
            return self.goes_on(node)
        inside = self.goes_on(node) if node.get("type") == "grouplist" else node.get("type") == "group" and (
            self.page(node) or set(self.place(node).values()) <= {"", "0"})  # (one without a place is as wide as what it is in)
        return inside and any(self.draws(one) and self.opens(one, seen) for one in node)

    def whole(self, node):
        """Whether a control goes from side to side of what it is in"""
        place = self.place(node)
        return place["left"] in ("", "0") and place["right"] in ("", "0") and (
            place["width"] == "100%" and place["centerleft"] in ("", "50%") or not place["width"] and not place["centerleft"])

    def page(self, node):
        """Whether it is a group that is a page in the middle already"""
        place = self.place(node)
        return node.get("type") == "group" and place["centerleft"] == "50%" and place["width"] == "1920"

    def apart(self, node):
        """Whether it takes the place that it has in the screen, and not in the page"""
        if node.tag == "include":
            return self.name(node) in EDGE
        place, whole = self.place(node), self.whole(node)
        return bool(self.given(node)) or bool(place["centerleft"]) and not whole or place["left"] == "3000" or (
            node.get("type") in PICTURES and whole)

    def mixed(self, node, seen=()):
        """Whether something that is in it has to go apart, and it lets it: a group from side to side, or an include"""
        if self.name(node) in EDGE if node.tag == "include" else self.given(node):
            return False
        if node.tag == "include":
            if self.name(node) in seen:
                raise ValueError(f"{self.name(node)} asks for itself")
            inside = [one for body in self.bodies(self.name(node)) for one in body]
            seen = (*seen, self.name(node))
        elif self.page(node) or (node.get("type") == "group" and self.whole(node)):
            inside = list(node)
        else:
            return False
        return any(self.draws(one) and (self.apart(one) or self.mixed(one, seen)) for one in inside)

    def settle(self, parent):
        """What parent has goes to the middle, one group for all that is together, but for what goes apart"""
        run = None
        for node in list(parent):
            if not self.draws(node):
                continue
            if self.mixed(node) or self.page(node) and self.opens(node):
                run = None
                self.inside(node)
                continue
            if self.opens(node):
                run = None
                self.to_the_edge(parent, node)
                continue
            if self.apart(node):
                run = None
                continue
            at = list(parent).index(node)
            parent.remove(node)
            if run is None:
                run = ET.Element("control", type="group")
                ET.SubElement(run, "centerleft").text = "50%"
                ET.SubElement(run, "width").text = "1920"
                parent.insert(at, run)
                self.made += 1
            run.append(node)

    def to_the_edge(self, parent, node):
        """In a group that begins where the page does and ends where the screen does: from 960 before the middle of it"""
        half, page = ET.Element("control", type="group"), ET.Element("control", type="group")
        for group, left, tag, size in ((half, "50%", "width", "50%"), (page, "-960", "right", "0")):
            ET.SubElement(group, "left").text = left
            ET.SubElement(group, tag).text = size
        at = list(parent).index(node)
        parent.remove(node)
        page.append(node)
        half.append(page)
        parent.insert(at, half)
        self.made += 1
        self.open(node)

    def open(self, node, stack=False):
        """The rows in it go on, and what is beside them keeps the width of the page"""
        if node.tag == "include":
            self.beside(node, stack)
            if self.name(node) not in self.opened:
                self.opened.add(self.name(node))
                for body in self.bodies(self.name(node)):
                    if self.name(node) in BESIDE:
                        for one in body.findall("control"):
                            self.go_on(one)
                            if one.get("type") in PICTURES:  # what is over the rows at the top: from edge to edge
                                one.find("left").text = "-1920"
                    else:
                        self.beside(body, stack)
            return
        self.go_on(node)
        if node.get("type") not in ROWS:
            self.beside(node, node.get("type") == "grouplist")

    def go_on(self, node):
        if self.goes_on(node):
            for one in self.holders(node):
                for wide in one.findall("width"):
                    wide.tag, wide.text = "right", "0"

    def beside(self, parent, stack):
        run = None
        for node in list(parent):
            if not self.draws(node):
                continue
            if self.opens(node):
                run = None
                self.open(node, stack)
            elif not stack:  # (in a list of groups each one has a place of its own)
                at = list(parent).index(node)
                parent.remove(node)
                if run is None:
                    run = ET.Element("control", type="group")
                    ET.SubElement(run, "width").text = "1920"
                    parent.insert(at, run)
                run.append(node)
            elif node.tag == "control" and not any(self.place(node).values()):
                ET.SubElement(node, "width").text = "1920"

    def inside(self, node):
        if node.tag == "control":
            if self.page(node):
                node.remove(node.find("centerleft"))
                node.find("width").text = "100%"
            self.settle(node)
        elif self.name(node) not in self.done:
            self.done.add(self.name(node))
            before = self.made
            for body in self.bodies(self.name(node)):
                self.settle(body)
            if self.made > before:
                self.split.add(self.name(node))

    def check(self):
        """An include that was settled is of a page: in a group of the middle it would go there twice. And no row is cut there"""
        for name, root in self.files.items():
            for group in root.iter("control"):
                if self.page(group):
                    if self.opens(group):
                        raise ValueError(f"{name}: a row of cards that goes on past the edge is cut at that of the page")
                    for one in group.iter("include"):
                        if self.name(one) in self.split and not one.get("name"):
                            raise ValueError(f"{name}: {self.name(one)} is as wide as the screen, and is asked for in a page")


def middle(files):
    """Each window with what is not as wide as the screen in the middle 1920 of it. How many groups were made"""
    wide = Wide(files)
    for name, root in files.items():
        controls = root.find("controls")
        if root.tag == "window" and controls is not None and name not in LEFT:
            wide.settle(controls)
    wide.check()
    return wide.made
