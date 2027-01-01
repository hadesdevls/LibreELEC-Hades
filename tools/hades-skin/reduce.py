# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The XML of the skin with the rules of rules.py put in place, and without what they leave with no use."""
import re

import logic
import rules

CONDITIONS = {"visible", "enable", "selected", "usealttexture", "expression", "start", "stop", "reset"}
ORDER = re.compile(r"\w+(\.\w+)?(\(.*\))?", re.S)
INFO = re.compile(r"\$(INFO|ESCINFO|VAR|ESCVAR)\[")

def closing(text, at):
    """Where the bracket that is open at `at` closes"""
    deep = 0
    for place in range(at, len(text)):
        deep += {"[": 1, "]": -1}.get(text[place], 0)
        if deep == 0:
            return place
    raise ValueError(f"a bracket does not close: {text}")


def split(text):
    """a,b(c,d),e -> three"""
    out, deep, part = [], 0, ""
    for char in text:
        deep += {"(": 1, "[": 1, ")": -1, "]": -1}.get(char, 0)
        if char == "," and deep == 0:
            out.append(part)
            part = ""
        else:
            part += char
    return [*out, part]


class Reduce:
    def __init__(self, files):
        self.files = files  # name of the file: root of its tree
        self.used = set()  # rules that found something
        self.told = []
        self.expressions, self.empty = {}, set()
        self.changed = True

    def tell(self, *what):
        line = " ".join(map(str, what))
        if line not in self.told:
            self.told.append(line)

    # words

    def rule(self, table, name, text, whole=True):
        for at, pattern in enumerate(table):
            if (pattern.fullmatch if whole else pattern.search)(text):
                self.used.add((name, at))
                return True
        return False

    def is_empty(self, label):
        label = label.strip()
        if label.startswith("$INFO[") and label.endswith("]"):
            label = split(label[6:-1])[0]
        if label.startswith("$VAR["):
            return split(label[5:-1])[0] in self.empty
        return self.rule(rules.EMPTY, "empty", label)

    def rename(self, text):
        for at, (pattern, to) in enumerate(rules.LABELS):
            text, times = pattern.subn(to, text)
            if times:
                self.used.add(("labels", at))
        return text

    def knows(self, part):
        """What is known of a part of a condition"""
        match = re.fullmatch(r"\$EXP\[(\w+)\]", part)
        if match:
            return rules.KNOWN.get(match[1], self.expressions.get(match[1]))
        if part.lower() in ("true", "false"):
            return part.lower() == "true"
        if self.rule(rules.FALSE, "false", part):
            return False
        if self.rule(rules.TRUE, "true", part):
            return True
        if ".property(" in part.lower() and self.rule(rules.EMPTY, "empty", part):
            return False  # a property that is asked for as a condition
        match = re.fullmatch(r"(String|Integer)\.(\w+)\((.*)\)", part, re.S | re.I)
        if not match:
            return None
        kind, what = match[1].lower(), match[2].lower()
        given = split(match[3])
        bare = [self.is_empty(one) for one in given]
        if not any(bare):
            return None
        if kind == "string":
            if what == "isempty":
                return True
            if what == "isequal":
                if bare[0] and len(given) > 1:
                    other = given[1].strip()
                    return True if not other or bare[1] else False if re.fullmatch(r"[^$()]+", other) else None
                return None
            if what in ("startswith", "endswith", "contains"):
                return False if bare[0] else None
        if kind == "integer" and bare[0] and len(given) > 1 and re.fullmatch(rules.NUMBER, given[1].strip()):
            number = int(given[1])
            return {"isgreater": 0 > number, "isgreaterorequal": 0 >= number, "isless": 0 < number,
                    "islessorequal": 0 <= number, "isequal": 0 == number, "iseven": True, "isodd": False}.get(what)
        return None

    @staticmethod
    def has_known(text):
        """Whether something in it may be known: the rest is left as it is written"""
        return bool(re.search(r"\$EXP\[|\$VAR\[|\b(true|false)\b", text, re.I)) or \
            any(one.search(text) for one in (*rules.EMPTY, *rules.FALSE, *rules.TRUE))

    def condition(self, text):
        """The text, or True or False"""
        named = self.rename(text)
        if not self.has_known(named):
            return named
        try:
            result, _ = logic.known(named, self.knows)
        except ValueError:
            return named  # what is no condition by itself, as one with a parameter for an operator
        return result

    def label(self, text):
        """A text without what is always empty"""
        text = self.rename(text)
        at = 0
        while (match := INFO.search(text, at)):
            end = closing(text, match.end() - 1)
            inside = text[match.end():end]
            name = split(inside)[0]
            empty = name in self.empty if "VAR" in match[1] else self.is_empty(name)
            if empty:
                text = text[:match.start()] + text[end + 1:]
                at = match.start()
            else:
                at = match.end()
        return text

    def order(self, text):
        """The orders to give instead, or None if they are none of ours"""
        for at, (pattern, to) in enumerate(rules.ORDERS):
            match = pattern.match(text.strip())
            if match:
                self.used.add(("orders", at))
                if to is None:
                    return []
                return to(match) if callable(to) else [match.expand(one) for one in to]
        return None

    # trees

    def run(self):
        while self.changed:
            self.changed = False
            self.know()
            for name in sorted(self.files):
                for key in rules.ATTRIBUTES & set(self.files[name].attrib):
                    del self.files[name].attrib[key]
                self.node(self.files[name], name)
        for table, name in ((rules.EMPTY, "empty"), (rules.FALSE, "false"), (rules.TRUE, "true"), (rules.LABELS, "labels"),
                            (rules.ORDERS, "orders")):
            for at, one in enumerate(table):
                if (name, at) not in self.used:
                    pattern = one if name in ("empty", "false", "true") else one[0]
                    raise ValueError(f"nothing has this any more: {pattern.pattern}")

    def know(self):
        """The expressions that are always the same, and the variables that never have anything"""
        for root in self.files.values():
            for node in root.findall("expression"):
                value = self.condition(node.text or "")
                if isinstance(value, bool) and self.expressions.get(node.get("name")) is not value:
                    self.expressions[node.get("name")] = value
                    self.changed = True
            for node in root.findall("variable"):
                name = node.get("name")
                if name not in self.empty and not any((value.text or "").strip() for value in node.findall("value")):
                    self.empty.add(name)
                    self.changed = True

    def text_of(self, node):
        return (node.text or "").strip()

    def node(self, parent, where):
        gone = False  # an unconditional value: those after it say nothing
        for child in list(parent):
            tag = child.tag
            if tag in rules.TAGS:
                parent.remove(child)
                self.used.add(("tag", tag))
                self.changed = True
                continue
            for key in list(child.attrib):
                if key in rules.ATTRIBUTES or key == "default" and parent.tag == "control" and tag == "views":
                    if key == "hadeswide" and child.get(key) in ("posters", "landscape", "tiles"):
                        child.set("drop", "1")
                    del child.attrib[key]
                    self.changed = True
            if child.get("drop"):
                parent.remove(child)
                self.changed = True
                continue
            condition = child.get("condition")
            if condition is not None and tag != "param":
                value = self.condition(condition)
                if value is False:
                    parent.remove(child)
                    self.changed = True
                    continue
                if value is True and tag == "animation":  # that is nothing without its condition
                    value = "true"
                if value is True:
                    del child.attrib["condition"]
                    self.changed = True
                elif value != condition:
                    child.set("condition", value)
                    self.changed = True
            if tag == "value" and parent.tag == "variable":
                if gone:
                    parent.remove(child)
                    self.changed = True
                    continue
                gone = child.get("condition") is None
            if tag in CONDITIONS and self.text_of(child):
                old = self.text_of(child)
                value = self.condition(old)
                if value is False and old.lower() != "false":
                    if tag == "visible" or tag == "enable":
                        parent.set("drop", tag)
                        self.changed = True
                        return
                    child.text = "false"
                    self.changed = True
                elif value is True and old.lower() != "true":
                    self.changed = True
                    if tag in ("visible", "enable"):
                        parent.remove(child)
                        continue
                    child.text = "true"
                elif isinstance(value, str) and value != old:
                    child.text = value
                    self.changed = True
            elif len(child) == 0 and self.text_of(child) and self.orders(parent, child, where):
                continue
            elif len(child) == 0 and child.text and "$" in child.text:
                self.write(child, None, self.label(child.text))
            for key, value in list(child.attrib.items()):
                if key != "condition" and ("$" in value or "(" in value):
                    self.write(child, key, self.param(value) if tag == "param" else self.label(value))
            had = {kind: len(child.findall(kind)) for kind in ("control", "onclick", "item")}
            self.node(child, where)
            left = {kind: len(child.findall(kind)) for kind in had}
            name = f"{where}: {tag} {child.get('type') or child.get('name') or child.get('content') or ''} " \
                   f"{child.get('id') or ''}".strip()
            why = child.attrib.pop("drop", None)
            if not why and had["onclick"] and not left["onclick"] and tag in ("control", "item"):
                why = "it has no order left"
            if not why and tag in ("control", "content") and had["control"] + had["item"] and \
                    not left["control"] + left["item"] and child.find("include") is None:
                why = "it has nothing inside"
            if why:
                self.tell(name, "goes:", why)
                parent.remove(child)
                self.changed = True

    def orders(self, parent, child, where):
        """An order goes, or others take its place. True if the node is no longer there"""
        text = self.text_of(child)
        if not ORDER.fullmatch(text):
            return False
        new = self.order(text)
        if new is None:
            return False
        if not new and [one for one in parent if one is not child and one.tag == child.tag]:
            self.tell(f"{where}: {parent.tag} {parent.get('type') or ''} {parent.get('id') or ''} does no longer do {text}")
        at = list(parent).index(child)
        parent.remove(child)
        for offset, one in enumerate(new):
            other = child.makeelement(child.tag, dict(child.attrib))
            other.text = one
            parent.insert(at + offset, other)
        self.changed = True
        return True

    def param(self, value):
        """What is given to an include: a condition, an order or a text"""
        if ORDER.fullmatch(value.strip()):
            new = self.order(value)
            if new is not None:
                if len(new) != 1:
                    self.tell("an include is given", value, "which here is", new)
                return new[0] if new else ""
        if re.search(r"\b(String|Integer|Window|Skin|System|Player|Control|Container)\.\w+\(|\$EXP\[", value) and \
                not value.lstrip().startswith("$INFO"):
            result = self.condition(value)
            if isinstance(result, bool):
                return "true" if result else "false"
            value = result
        return self.label(value)

    def write(self, node, key, value):
        old = node.text if key is None else node.get(key)
        if old == value:
            return
        if key is None:
            node.text = value
        else:
            node.set(key, value)
        self.changed = True
