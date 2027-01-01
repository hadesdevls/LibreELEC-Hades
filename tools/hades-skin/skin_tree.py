# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The windows of a skin as Kodi has them once its includes, parameters, constants and expressions are in place.

After CGUIIncludes (guilib/GUIIncludes.cpp). Conditions of includes are not decided here: what they hold is kept with the
condition in `if`, since a skin is right only if everything that it can show is.
"""
import copy
import re
from pathlib import Path
from xml.etree import ElementTree as ET

PARAM = re.compile(r"\$PARAM\[")
VARIABLE = re.compile(r"\$(?:ESC)?VAR\[([^\],]+)")
EXP = re.compile(r"\$EXP\[([^\]]*)\]")


class Skin:
    def __init__(self, folder, constant_nodes=(), constant_attributes=()):
        """`folder`: that of the skin, or its XML as {name of the file: root}"""
        self.files = folder if isinstance(folder, dict) else None
        self.folder = None if self.files else Path(folder)
        self.xml = None if self.files else self.folder / "xml"
        self.includes, self.constants, self.expressions, self.variables, self.defaults = {}, {}, {}, {}, {}
        self.conditions_of_files, self.wrong, self.used, self.where = [], [], set(), {}
        self.nodes, self.attributes = set(constant_nodes), set(constant_attributes)
        self.loaded = []
        self.load("Includes.xml")

    def has(self, name):
        return name in self.files if self.files else (self.xml / name).is_file()

    def read(self, name):
        if self.files:
            return copy.deepcopy(self.files[name])
        parser = ET.XMLParser(target=ET.TreeBuilder(insert_comments=False))
        return ET.parse(self.xml / name, parser).getroot()

    def load(self, name, condition=""):
        if name in self.loaded:
            return
        self.loaded.append(name)
        if not self.has(name):
            self.wrong.append(f"{name}: it is included and is not there")
            return
        root = self.read(name)
        self.conditions_of_files.append((name, condition))
        for node in root:
            key = node.get("name")
            if node.tag == "default":
                self.defaults.setdefault(node.get("type"), node)
            elif node.tag == "constant":
                self.constants.setdefault(key, (node.text or "").strip())
            elif node.tag == "expression":
                self.expressions.setdefault(key, (node.text or "").strip())
            elif node.tag == "variable":
                self.variables.setdefault(key, node)
                self.where.setdefault(("variable", key), name)
            elif node.tag == "include":
                if key:
                    if key in self.includes and not condition:
                        self.wrong.append(f"{name}: the include {key} is twice")
                    self.includes[key] = node
                    self.where[("include", key)] = name
                elif node.get("file"):
                    self.load(node.get("file"), node.get("condition", ""))

    # what CGUIIncludes does with a window

    def constant(self, text):
        return ",".join(self.constants.get(part, part) for part in text.split(","))

    def expression(self, text, seen=()):
        def one(match):
            name = match[1]
            if name not in self.expressions or name in seen:
                self.wrong.append(f"the expression {name} is not there")
                return "false"
            self.used.add(("expression", name))
            return "[" + self.expression(self.expressions[name], (*seen, name)) + "]"
        return EXP.sub(one, text)

    def fill(self, text, values):
        """$PARAM[] of a text with its values; one that has none is empty"""
        while (match := PARAM.search(text)):
            end = text.index("]", match.end())
            text = text[:match.start()] + values.get(text[match.end():end], "") + text[end + 1:]
        return text

    def fill_node(self, node, values):
        for key, value in list(node.attrib.items()):
            if "$PARAM[" in value:
                node.set(key, self.fill(value, values))
        if node.text and "$PARAM[" in node.text:
            node.text = self.fill(node.text, values)
        for child in node:
            self.fill_node(child, values)

    def resolve(self, node, depth=0):
        """Includes of what is within a node, in place"""
        if depth > 60:
            raise ValueError("includes without an end")
        again = True
        while again:
            again = False
            for at, child in enumerate(list(node)):
                if child.tag != "include":
                    continue
                name = child.get("content") or (child.text or "").strip()
                condition = child.get("condition", "")
                if child.get("file"):
                    self.load(child.get("file"), condition)
                node.remove(child)
                again = True
                if not name:
                    break
                if "$" in name:
                    self.wrong.append(f"an include with no name: {name}")
                    break
                known = self.includes.get(name)
                if known is None:
                    self.wrong.append(f"the include {name} is not there")
                    break
                self.used.add(("include", name))
                values, body = {}, known
                for param in known.findall("param"):
                    values[param.get("name")] = param.get("default", param.text or "")
                if known.find("definition") is not None:
                    body = known.find("definition")
                given = {p.get("name"): p.get("value", (p.text or "")) for p in child.findall("param")}
                if known.find("definition") is not None:
                    text = ET.tostring(known, "unicode")
                    self.wrong += [f"{name}: it has no {key}" for key in given
                                   if key not in values and f"$PARAM[{key}]" not in text]
                values.update(given)
                inside = [c for c in child if c.tag != "param"]
                pieces = copy.deepcopy(body)
                for param in pieces.findall("param"):
                    pieces.remove(param)
                self.fill_node(pieces, values)
                self.nest(pieces, inside)
                for offset, piece in enumerate(list(pieces)):
                    if condition:
                        piece.set("if", f"[{condition}]" + (f" + {piece.get('if')}" if piece.get("if") else ""))
                    node.insert(at + offset, piece)
                if len(pieces) == 0 and (pieces.text or "").strip():
                    node.text = (node.text or "") + pieces.text
                break
        for child in node:
            self.resolve(child, depth + 1)

    def nest(self, node, inside):
        for child in list(node):
            if child.tag == "nested":
                at = list(node).index(child)
                node.remove(child)
                for offset, piece in enumerate(inside):
                    node.insert(at + offset, copy.deepcopy(piece))
            else:
                self.nest(child, inside)

    def finish(self, node):
        """Constants and expressions"""
        if len(node) == 0 and node.tag in self.nodes and node.text:
            node.text = self.constant(node.text.strip())
        for key, value in node.attrib.items():
            if key in self.attributes:
                node.set(key, self.constant(value))
            if "$EXP[" in value:
                node.set(key, self.expression(value))
        if node.text and "$EXP[" in node.text:
            node.text = self.expression(node.text)
        for child in node:
            self.finish(child)

    def default(self, node):
        for control in node.iter("control"):
            base = self.defaults.get(control.get("type"))
            if base is not None:
                have = {c.tag for c in control}
                for piece in base:
                    if piece.tag not in have:
                        control.append(copy.deepcopy(piece))

    def window(self, name):
        root = self.read(name)
        self.resolve(root)
        self.default(root)
        self.resolve(root)
        self.finish(root)
        return root

    def variable(self, name):
        node = copy.deepcopy(self.variables[name])
        for value in node.findall("value"):
            if value.get("condition"):
                value.set("condition", self.expression(value.get("condition")))
        return node

    def windows(self):
        """Files that are a window of their own"""
        for name in sorted(self.files or (path.name for path in self.xml.glob("*.xml"))):
            if name not in self.loaded and self.read(name).tag == "window":
                yield name

    def ids(self, name):
        return {control.get("id") for control in self.window(name).iter("control") if control.get("id")}

    def reach(self):
        """Every include, variable and expression that a window comes to ask for"""
        todo = []
        for name in self.windows():
            todo += VARIABLE.findall(ET.tostring(self.window(name), "unicode"))
        while todo:
            name = todo.pop()
            if name in self.variables and ("variable", name) not in self.used:
                self.used.add(("variable", name))
                todo += VARIABLE.findall(ET.tostring(self.variable(name), "unicode"))
        for _, condition in self.conditions_of_files:
            self.expression(condition)
        return self.used
