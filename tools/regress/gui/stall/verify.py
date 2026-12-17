#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Check thread coverage and distinguish a shared wait from missing stack data."""

import re
import sys
from pathlib import Path


def verify(text):
    start, sep, report = text.partition("pause\n")
    if not sep or "GUI:" in start or not report.endswith("released\nreleased\ndone\n"):
        return False
    expected = re.fullmatch(r"expected (\d+) (\d+) (\d+)\n", start)
    header = re.search(r"GUI: (\d+) threads, interface (\d+), watcher (\d+)", report)
    if not expected or not header or report.count("no pass of the interface loop") != 1:
        return False
    main, a, b = expected.groups()
    count, interface, watcher = header.groups()
    if main != interface or int(count) != 4 or len({main, a, b, watcher}) != 4:
        return False
    rows = re.findall(r"^GUI: thread (\d+) (?!Kodi calls:)(.+)$", report, re.M)
    if len(rows) != 4 or set(dict(rows)) != {main, a, b, watcher}:
        return False
    if "interface" not in dict(rows)[main] or dict(rows)[watcher] != "reporting":
        return False
    groups = set()
    for tid in (a, b):
        row = dict(rows)[tid]
        m = re.search(r"futex #(\d+), at .*, stack: .*stall_watch\+0x", row)
        if not m or re.search(r"(/|(?<!\+)0x[0-9a-f]{9,})", row):
            return False
        groups.add(m.group(1))
        if not re.search(r"GUI: thread " + tid + r" Kodi calls: .*WaitForWindow", report):
            return False
    return len(groups) == 1


if __name__ == "__main__":
    data = Path(sys.argv[1]).read_text(encoding="utf-8")
    if not verify(data):
        sys.exit("Incomplete or unexpected stall report")
    for bad in (re.sub(r"GUI: thread \d+ futex.*\n", "", data, count=1),
                data.replace("WaitForWindow", "unknown"),
                re.sub(r"futex #\d+", "futex #999", data, count=1),
                "GUI: unexpected report\n" + data):
        if verify(bad):
            sys.exit("Accepted a damaged report")
    print("STALL WATCH PASSED")
