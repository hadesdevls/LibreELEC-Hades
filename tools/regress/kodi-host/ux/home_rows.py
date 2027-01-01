#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Check the rows of add-ons in the sections of Home, and the page where they are chosen."""

from pathlib import Path
import re
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
import home_sources  # noqa: E402


def refreshed_row(guilib):
    # Real list and panel selection on a refresh. Only the provider and screen are simulated.
    out = []
    for control, methods in (
            ('GUIBaseContainer', 'GetOffsetRange GetRows GetSelectedItem CorrectOffset UpdateListProvider'),
            ('GUIListContainer', 'ValidateOffset SelectItem'),
            ('GUIPanelContainer', 'ValidateOffset SelectItem GetRows CorrectOffset')):
        source = (guilib / (control + '.cpp')).read_text()
        for method in methods.split():
            pattern = rf'^(?:bool|int|unsigned int|void) C{control}::{method}\(.*?^}}$'
            bodies = re.findall(pattern, source, re.M | re.S)
            if len(bodies) != 1:
                raise ValueError(f'Expected one {control} definition of {method}')
            out.append(bodies[0])
    return '\n'.join(out) + '\n'


def build(windows, work, edits={}):
    (work / 'refreshed_row.inc').write_text(refreshed_row(windows.parent / 'guilib'))
    return home_sources.build(windows, work, edits, 'home_rows')


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as directory:
        exe = build(Path(sys.argv[1]).resolve() / 'xbmc/windows', Path(directory))
        subprocess.run([exe], check=True, timeout=15)
