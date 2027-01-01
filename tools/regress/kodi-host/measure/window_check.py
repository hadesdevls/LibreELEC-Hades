#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# The windows of Hades that go over everything, as Kodi reads them: a label that is only a number is one of its texts
# (0 is "Programs"), and a text that is asked for by its number has to be there. usage: window_check.py <kodi tree>
import glob, os, re, sys

tree = sys.argv[1]
text = open(os.path.join(tree, "addons/resource.language.en_gb/resources/strings.po"), encoding="utf-8").read()
there = set(re.findall(r'^msgctxt "#(\d+)"$', text, re.M))
checks, failed = 0, 0


def check(good, what):
    global checks, failed
    checks += 1
    if not good:
        failed += 1
        print("FAIL", what)


files = sorted(glob.glob(os.path.join(tree, "system/hades/overlays/*.xml")))
check(len(files) >= 2, "the windows")
for path in files:
    name, xml = os.path.basename(path), open(path, encoding="utf-8").read()
    numbers = [label for label in re.findall(r"<label[^>]*>([^<]*)</label>", xml) if label.strip().isdigit()]
    check(not numbers, f"{name}: a number alone is a text of Kodi: {numbers}")
    gone = {number for number in re.findall(r"\$LOCALIZE\[(\d+)\]", xml)} - there
    check(not gone, f"{name}: texts that are not there: {sorted(gone)}")
print(f"WINDOWS {'FAILED' if failed else 'PASSED'}: {checks} checks, {failed} failed")
sys.exit(failed > 0)
