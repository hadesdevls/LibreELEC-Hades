# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""What nothing asks for any more: includes, variables, expressions, maps, constants and pictures."""
import re

PARAM = re.compile(r"\$PARAM\[(\w+)\]")
ASKED = re.compile(r"\$(VAR|ESCVAR|EXP|MAP)\[\s*((?:\$PARAM\[\w+\]|[^\[\],$])+)")
KINDS = {"VAR": "variable", "ESCVAR": "variable", "EXP": "expression", "MAP": "map"}
CONSTANT_TAGS = {"constant"}


class Prune:
    def __init__(self, files, constant_nodes, constant_attributes):
        self.files = files
        self.constant_nodes, self.constant_attributes = set(constant_nodes), set(constant_attributes)
        self.gone = []

    def texts(self, node):
        for one in node.iter():
            if one.text and one.text.strip():
                yield one, one.tag, None, one.text.strip()
            for key, value in one.attrib.items():
                yield one, one.tag, key, value

    def asks(self, node, wanted):
        """What is asked for by this, as patterns where a parameter is part of the name"""
        def add(kind, name):
            wanted.add((kind, name.strip()))
        for one, tag, key, text in self.texts(node):
            for match in ASKED.finditer(text):
                add(KINDS[match[1]], match[2])
            if tag == "include" and (key is None or key == "content"):
                add("include", text)
            if (key is None and tag in self.constant_nodes) or key in self.constant_attributes:
                for part in text.split(","):
                    if re.fullmatch(r"(?:\$PARAM\[\w+\]|\w)+", part.strip()):
                        add("constant", part)
            if tag == "param" and re.fullmatch(r"\w+", text):  # a constant that is given to an include
                add("constant", text)

    def run(self):
        named = {}
        for root in self.files.values():
            for node in root:
                if node.tag in ("include", "variable", "expression", "map", "constant") and node.get("name"):
                    named.setdefault((node.tag, node.get("name")), []).append((root, node))
        wanted = set()
        for root in self.files.values():
            for node in root:
                if (node.tag, node.get("name")) not in named or root.tag != "includes":
                    self.asks(node, wanted)
        kept, todo = set(), wanted
        while todo:
            more = set()
            for kind, name in todo:
                if "$PARAM" in name:
                    pattern = re.compile(".*".join(re.escape(part) for part in PARAM.split(name)[::2]))
                    found = [key for key in named if key[0] == kind and pattern.fullmatch(key[1])]
                else:
                    found = [(kind, name)] if (kind, name) in named else []
                for key in found:
                    if key not in kept:
                        kept.add(key)
                        for _, node in named[key]:
                            for child in node:
                                self.asks(child, more)
                            if node.text and node.text.strip():
                                self.asks(node, more)
            todo = more
        for key, places in named.items():
            if key not in kept:
                for root, node in places:
                    root.remove(node)
                self.gone.append(key)
        return self.empty()

    def empty(self):
        """An include with nothing in it, and who asks for it"""
        void = set()
        for root in self.files.values():
            for node in list(root):
                if node.tag == "include" and node.get("name"):
                    body = node.find("definition") if node.find("definition") is not None else node
                    if not [one for one in body if one.tag not in ("param", "definition")] and not (body.text or "").strip():
                        void.add(node.get("name"))
                        root.remove(node)
                        self.gone.append(("include", node.get("name")))
        if not void:
            return False
        for root in self.files.values():
            for parent in root.iter():
                for node in list(parent):
                    if node.tag == "include" and (node.get("content") in void or
                                                  not node.get("name") and (node.text or "").strip() in void):
                        parent.remove(node)
        return True
