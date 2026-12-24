#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""Build the picture profile editor with synthetic Kodi dialogs and private local files."""
from pathlib import Path
import sys


def part(text, start, stop):
    if text.count(start) != 1 or text.count(stop) != 1 or text.index(start) >= text.index(stop):
        raise SystemExit(f"Could not isolate {start}")
    return text[text.index(start):text.index(stop)].rstrip()


def insert(label, text):
    global src
    marker = '// ' + label
    if src.count(marker) != 1:
        raise SystemExit(f"Missing or duplicate marker {label}")
    src = src.replace(marker, text)


root = Path(sys.argv[1]) / 'xbmc'
src = Path(__file__).with_name('editor_test.cpp').read_text(encoding='utf-8')
sp = (root / 'filesystem/SpecialProtocol.cpp').read_text(encoding='utf-8')
pk = (root / 'settings/HadesProfilesKodi.cpp').read_text(encoding='utf-8')
kh = (root / 'settings/HadesProfilesKodi.h').read_text(encoding='utf-8')
insert('PROFILE_DIRECTORY', 'namespace\n{\n' + part(
    sp, 'std::atomic<std::shared_ptr<const std::string>> g_profileDirectory;',
    'void CSpecialProtocol::SetXBMCPath('))
insert('EDITOR_KEYS', next(line for line in kh.splitlines()
                           if line.startswith('constexpr const char* SETTING_TEXT =')))
insert('VALIDATION', part(pk, 'std::optional<int> CurrentOf(', '\n} // namespace\n\nstatic void DecideProfile('))
insert('EDITOR_CODE', part(pk, 'std::string ScanName(',
                           '\n} // namespace\n\nCProfilesSettings& CProfilesSettings::GetInstance()'))
Path(sys.argv[2]).write_text(src, encoding='utf-8')
