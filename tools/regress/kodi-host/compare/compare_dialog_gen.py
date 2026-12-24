#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The dialog of the comparison of two picture profiles, its own two files with the parts of Kodi that it uses made in
compare_dialog_test.cpp, and its clock too.

Usage: compare_dialog_gen.py <Kodi tree> <file>
"""
from pathlib import Path
import re
import sys

folder = Path(sys.argv[1]) / 'xbmc/dialogs'
text = ''
for name in ('GUIDialogHadesCompare.h', 'GUIDialogHadesCompare.cpp'):
    source = (folder / name).read_text(encoding='utf-8')
    source = re.sub(r'^#(include "|pragma once).*\n', '', source, flags=re.M)
    text += source + '\n'
assert text.count('std::chrono::steady_clock::now()') == 2
text = text.replace('std::chrono::steady_clock::now()', 'TestNow()')
Path(sys.argv[2]).write_text(text, encoding='utf-8')
