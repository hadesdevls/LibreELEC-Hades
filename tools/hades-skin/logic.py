# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The conditions of a skin with some of their parts already known: `[a + b] | !c` with a false and c unknown is `!c`.

The grammar is that of InfoExpression (interfaces/info/InfoExpression.cpp of Kodi): `!` before `+` before `|`, and square
brackets. A part goes back as it was written, and a condition in which nothing is known is not touched at all.
"""


def tokens(text):
    """Operators and parts. What is within `$NAME[...]` or `(...)` belongs to the part it is in."""
    out, part, deep, at = [], "", 0, 0
    while at < len(text):
        char = text[at]
        if deep or (char == "[" and part and part[-1].isalnum() and "$" in part):
            deep += {"[": 1, "(": 1, "]": -1, ")": -1}.get(char, 0)
            part += char
        elif char == "(":
            deep += 1
            part += char
        elif char in "[]+|!":
            if part.strip():
                out.append(part.strip())
            out.append(char)
            part = ""
        else:
            part += char
        at += 1
    if deep:
        raise ValueError(f"brackets that do not close: {text}")
    if part.strip():
        out.append(part.strip())
    return out


def parse(text):
    left = tokens(text)

    def either():
        found = [both()]
        while left and left[0] == "|":
            left.pop(0)
            found.append(both())
        return ("|", found) if len(found) > 1 else found[0]

    def both():
        found = [one()]
        while left and left[0] == "+":
            left.pop(0)
            found.append(one())
        return ("+", found) if len(found) > 1 else found[0]

    def one():
        if not left:
            raise ValueError(f"something is missing in {text!r}")
        head = left.pop(0)
        if head == "!":
            return ("!", one())
        if head == "[":
            inside = either()
            if not left or left.pop(0) != "]":
                raise ValueError(f"brackets that do not close: {text!r}")
            return inside
        if head in "]+|":
            raise ValueError(f"{head!r} where a condition was expected in {text!r}")
        return head

    tree = either()
    if left:
        raise ValueError(f"{left[0]!r} is left over in {text!r}")
    return tree


def fold(tree, know):
    """The tree with what `know` says of its parts: True, False, None (nothing) or another tree"""
    if tree in (True, False):
        return tree
    if isinstance(tree, str):
        said = know(tree)
        return tree if said is None else said
    kind, inside = tree
    if kind == "!":
        inside = fold(inside, know)
        if isinstance(inside, bool):
            return not inside
        return inside[1] if isinstance(inside, tuple) and inside[0] == "!" else ("!", inside)
    ends = kind == "|"  # what decides the whole by itself
    kept = []
    for part in inside:
        part = fold(part, know)
        if part is ends:
            return ends
        if isinstance(part, bool):
            continue
        for piece in part[1] if isinstance(part, tuple) and part[0] == kind else [part]:
            if piece not in kept:
                kept.append(piece)
    if not kept:
        return not ends
    return kept[0] if len(kept) == 1 else (kind, kept)


def write(tree, inside=""):
    if isinstance(tree, bool):
        return "true" if tree else "false"
    if isinstance(tree, str):
        return tree
    kind, parts = tree
    if kind == "!":
        text = write(parts, "!")
        return "!" + (f"[{text}]" if isinstance(parts, tuple) else text)
    text = f" {kind} ".join(write(part, kind) for part in parts)
    return f"[{text}]" if kind == "|" and inside == "+" else text


def known(text, know):
    """(the condition, whether it changed): True or False where it no longer depends on anything"""
    tree = parse(text)
    result = fold(tree, know)
    if result == tree:
        return text, False
    return (result if isinstance(result, bool) else write(result)), True
