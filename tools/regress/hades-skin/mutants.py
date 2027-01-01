# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# The other direction of each check of run-hades-skin.sh: one exact edit that takes out what a check protects, the test that
# must fail then, and the failed checks that it may have (an ERE).
#   mutants.py list <test>            the names of the mutants of a test
#   mutants.py own <name>             the ERE
#   mutants.py apply <name> <tree>    makes the edit in a tree with tools/hades-skin
import sys

T = 'tools/hades-skin/'
MUTANTS = {
    # name: (test, file, text, in its place, failed checks)
    'either-is-both': ('tool', T + 'logic.py', '    ends = kind == "|"', '    ends = kind == "+"', '^FAIL: (a condition with some|the condition )'),
    'no-brackets': ('tool', T + 'logic.py', 'return f"[{text}]" if kind == "|" and inside == "+" else text', 'return text', '^FAIL: (a condition with some|the condition )'),
    'not-of-the-first': ('tool', T + 'logic.py', '(f"[{text}]" if isinstance(parts, tuple) else text)', 'text', '^FAIL: (a condition with some|the condition )'),
    'soft-is-whole': ('tool', T + 'moves.py', 'still = motion == "none" or motion == "soft" and kind.startswith("Move")', 'still = motion == "none"', '^FAIL: HadesMove(Wait80|200) with'),
    'waits-are-lost': ('tool', T + 'moves.py', 'if still and not (kind.endswith("Wait") and value >= LONG):', 'if still:', '^FAIL: HadesFadeWait400'),
    'it-beats-for-ever': ('tool', T + 'moves.py', 'STILL if was == "true" else f"[{was}] + {STILL}"', 'was', '^FAIL: what beats'),
    'a-parameter-hides-it': ('tool', T + 'prune.py', '                if "$PARAM" in name:', '                if False:', '^FAIL: what is asked for stays'),
    'empty-stays': ('tool', T + 'prune.py', '        return self.empty()', '        return False', '^FAIL: what is empty goes'),
    'its-own-value-lost': ('tool', T + 'skin_tree.py', 'param.get("default", param.text or "")', '""', '^FAIL: a parameter that is not given'),
    'behind-goes-too': ('tool', T + 'wide.py', '        return any(self.draws(one) and (self.apart(one) or self.mixed(one, seen)) for one in inside)\n', '        return False\n', '^FAIL: (a (page is in the middle|picture from side|group as wide)|an include (with|of))'),
    'the-veil-is-cut': ('tool', T + 'wide.py', 'node.get("type") in PICTURES and whole)', 'False)', '^FAIL: (a (page is in the middle|picture from side|group as wide)|an include (with|of))'),
    'the-menu-goes-in': ('tool', T + 'wide.py', 'return bool(self.given(node)) or bool(', 'return bool(', '^FAIL: the menu at the side'),
    'the-keys-at-one-side': ('tool', T + 'wide.py', 'place["width"] == "100%" and place["centerleft"] in ("", "50%")', 'place["width"] == "100%" and not place["centerleft"]', '^FAIL: a group as wide as the screen'),
    'cut-where-the-page-ends': ('tool', T + 'wide.py', '            if self.opens(node):\n                run = None\n                self.to_the_edge(parent, node)\n                continue\n', '', '^FAIL: (a row of cards goes on|the rows that a list|a list of groups is as wide|what is over the rows)'),
    'its-place-at-the-edge-too': ('tool', T + 'wide.py', 'ET.SubElement(run, "width").text = "1920"\n                    parent.insert(at, run)', 'parent.insert(at, run)', '^FAIL: a row of cards goes on'),
    'over-the-page-alone': ('tool', T + 'wide.py', '"-1920"', '"0"', '^FAIL: what is over the rows'),
    'a-row-that-is-cut': ('tool', T + 'wide.py', 'if self.opens(group):', 'if False:', '^FAIL: a row that is cut'),
    'as-wide-as-the-first': ('tool', T + 'names.py', 'if ord(letter) in one.cmap', 'if True', '^FAIL: a letter that the first font'),
    'a-name-that-is-cut': ('tool', T + 'names.py', 'return "2" if len(rows) <= 2 and all(self.width(row, SMALL) <= room for row in rows) else "3"', 'return "2"',
                           '^FAIL: and one that would be cut'),
    'three-lines-of-a-name': ('tool', T + 'names.py', 'len(rows) <= 2 and ', '', '^FAIL: and one that would be cut'),
    'rows-of-every-list': ('tool', T + 'names.py', 'f"!$PARAM[fits] | {when}" if row and one is node else when', 'when', '^FAIL: a row of a list'),
    'a-slice-of-a-name': ('tool', T + 'names.py', 'now = lines.whole(high, box.findtext("font"))', 'now = high', '^FAIL: its box ends in a whole line'),
    'twice-in-the-middle': ('tool', T + 'wide.py', '    wide.check()\n', '', '^FAIL: (an include of the whole screen|a row that is cut)'),
    'an-old-translation': ('tool', T + 'words.py', ' or found[0] != english else', ' else', '^FAIL: a translation of what it said before'),
    'its-number-stays': ('tool', T + 'words.py', '    renumber(files, change)\n', '', '^FAIL: and it is asked for by it'),
    'what-is-between-stays': ('tool', T + 'font.py', '                self.between(points, ends, change)\n', '                pass\n', '^FAIL: and drawn as it is at (5|6)00'),
    'its-parts-stay': ('tool', T + 'font.py', 'round(dx + mx)', 'dx', '^FAIL: and drawn as it is at (5|6)00'),
    'as-wide-as-the-regular': ('tool', T + 'font.py', 'round(wide + self.wider[glyph])', 'wide', '^FAIL: every letter is as wide'),

    'a-slice-of-a-line': ('tool', T + 'lines.py', 'height.text = str(now)', 'pass', '^FAIL: (a text |with the lines)'),
    'from-the-top': ('tool', T + 'lines.py', 'node.findtext("aligny") in ("center", "bottom")', 'False', '^FAIL: a text at the'),
    'only-what-is-given': ('tool', T + 'lines.py', '                            if param.get("value") is None:\n                                param.text = text', '                            if param.get("value") is None:\n                                pass', '^FAIL: (and the one that it has|one that has it in two places)'),

    'only-in-one-place': ('tool', T + 'lines.py', """one.findall(f"param[@name='{name}']")))""", """one.findall(f"param[@name='{name}']")) and 1)""", '^FAIL: one that has it in two places'),

    'a-codec-as-the-file-says-it': ('made', T + 'edits.py', '"dst", "dts", "flac"', '"dst", "dts"', '^FAIL: every codec that Estuary names'),
    'two-dots': ('made', T + 'edits.py', '        self.one_dot()\n', '', '^FAIL: the progress of a film'),
    'a-bar-that-goes': ('made', T + 'edits.py', """            self.drop(where, bars, "animation", lambda node: "$EXP[HadesByName]" in node.get("condition", ""))\n""", '', '^FAIL: the bar of a list'),
    'the-number-of-a-text': ('made', T + 'names.py', 'value = "$NUMBER[1]"', 'value = "1"', '^FAIL: every name of a menu'),
    'every-name-as-it-is': ('made', T + 'names.py', 'if self.width(text, LARGE) <= room:', 'if True:', '^FAIL: and is smaller where it is long'),
    'the-slice-is-made': ('made', T + 'make.py', 'lines.whole(some, files["Font.xml"], high)', 'pass', '^FAIL: (no text ends|it is not made)'),
    'the-weights-are-lost': ('made', T + 'make.py', '400 if weight is None else int(weight.text)', '400', '^FAIL: every letter keeps its weight'),
    'the-hour-is-in-it': ('made', T + 'make.py', 'info = zipfile.ZipInfo(f"{folder}/{name}", WHEN)', 'import time; time.sleep(.01); info = zipfile.ZipInfo(f"{folder}/{name}", time.localtime(time.time() - 9 * (time.time_ns() // 1000 % 997))[:6])',
                          '^FAIL: (the same sources|one date)'),
    'the-name-of-its-screen': ('made', T + 'make.py', '        node.set("aspect", f"{shape.numerator}:{shape.denominator}")\n', '', '^FAIL: the proportion of '),
    'no-letters-licence': ('made', T + 'make.py', '    out["fonts/Roboto-LICENSE.txt"] = source["fonts/roboto_license.txt"]\n', '', '^FAIL: the licences of the letters'),

    'any-condition': ('faults', T + 'check.py', '        for one in self.kodi.condition(plain):\n            self.bad(where, f"condition: {one}")\n', '', '^FAIL: a condition'),
    'any-button': ('faults', T + 'check.py', '        self.buttons()\n', '', '^FAIL: a button that does nothing'),
    'any-row': ('faults', T + 'check.py', '        self.ways()\n', '', '^FAIL: a row that the keys'),
    'any-circle': ('faults', T + 'check.py', '        self.cycles()\n', '', '^FAIL: a variable that asks for itself'),
}


def main():
    how = sys.argv[1]
    if how == 'list':
        print('\n'.join(name for name, m in MUTANTS.items() if m[0] == sys.argv[2]))
    elif how == 'own':
        print(MUTANTS[sys.argv[2]][4])
    else:
        test, name, text, other, own = MUTANTS[sys.argv[2]]
        path = sys.argv[3] + '/' + name
        with open(path, encoding='utf-8', newline='') as f:
            before = f.read()
        if before.count(text) != 1:
            sys.exit('%s: the text of %s is there %d times' % (name, sys.argv[2], before.count(text)))
        with open(path, 'w', encoding='utf-8', newline='') as f:
            f.write(before.replace(text, other))


main()
