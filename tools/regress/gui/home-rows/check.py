#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Verify a single Home run, including the service and every menu lookup."""

import re
import sys
from pathlib import Path

if len(sys.argv) != 2:
    sys.exit("Usage: check.py KODI_LOG")
log = Path(sys.argv[1]).read_text(encoding="utf-8", errors="replace")
steps = re.findall(r"Home test: ([^\r\n]*)", log)
if "no pass of the interface loop" in log:
    sys.exit("FAIL: stalled GUI after " + repr(steps[-1:]))
if steps != ["home", "20 rows", "getControl", "20 uncached and 20 cached", "PASS"]:
    sys.exit("FAIL: incomplete or unordered Home run " + repr(steps))
print("HOME ROWS PASSED")
