#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Check a fresh guest's kodi.log after the dialog closes, or at its timeout."""

import re
import sys
from pathlib import Path

if len(sys.argv) != 2:
    sys.exit("Usage: check.py KODI_LOG")
log = Path(sys.argv[1]).read_text(encoding="utf-8", errors="replace")
steps = re.findall(r"Dialog test: ([^\r\n]*)", log)
expected = ["begin", "empty focus", "getControl", "wrapped", "filled 400",
            "wrapped by focus", "removed controls", "16 distinct windows"]
if not re.search(r"Control 2000 in window \d+ .*a list without items yet", log):
    sys.exit("FAIL: empty list did not receive a focus request")
if "trying to add a second window with id" in log:
    sys.exit("FAIL: duplicate window ID")
if "no pass of the interface loop" in log:
    sys.exit("FAIL: stalled GUI after " + repr(steps[-1:]))
if steps[:len(expected)] != expected or len(steps) != len(expected) + 2 or steps[-1] != "PASS":
    sys.exit("FAIL: incomplete or unordered dialog results " + repr(steps))
services = re.fullmatch(r"services (\d+) (\d+)", steps[-2])
if not services or min(map(int, services.groups())) < 2:
    sys.exit("FAIL: missing service calls")
print("XML DIALOG PASSED")
