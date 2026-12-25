#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Check the rows of add-ons in the sections of Home, and the page where they are chosen."""

from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
import home_sources  # noqa: E402


def build(windows, work, edits={}):
    return home_sources.build(windows, work, edits, 'home_rows')


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as directory:
        exe = build(Path(sys.argv[1]).resolve() / 'xbmc/windows', Path(directory))
        subprocess.run([exe], check=True, timeout=15)
