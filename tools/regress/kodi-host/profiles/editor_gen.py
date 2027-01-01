#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""Build the picture profile editor with synthetic Kodi dialogs and private local files."""
from pathlib import Path
import sys
import xml.etree.ElementTree as ET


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
# The other three brightness controls must stay separate even if their values overlap.
definitions = (root / 'settings/Settings.h').read_text(encoding='utf-8')
xml = ET.parse(root.parent / 'system/settings/settings.xml')
constants = []
levels = []
for suffix in ('dvllpeak', 'dvcm40peak', 'dvhdr10peak', 'hdr10limit', 'dvsdrwhite', 'guiwhite'):
    key = 'videoscreen.hades' + suffix
    line, = [line for line in definitions.splitlines() if f'"{key}"' in line]
    constants.append(line)
    setting, = xml.findall(f".//setting[@id='{key}']")
    scale = [int(setting.findtext('constraints/' + name)) for name in ('minimum', 'maximum', 'step')]
    if len(levels) < 3 and (setting.get('type') != 'integer' or scale != [40, 4000, 10] or
                            setting.findtext('control/formatlabel') != '59838'):
        raise SystemExit(f"Check the peak brightness scale of {key}")
    low, high, step = scale
    levels.append(f'      Level{{"{key}", {low}, {high}, {step}, {int(setting.findtext("default"))}}}')
for key in ('dvllmanual', 'dvcm40manual', 'dvhdr10map'):
    line, = [line for line in definitions.splitlines() if f'"videoscreen.hades{key}"' in line]
    constants.append(line)
insert('BRIGHTNESS_KEYS', '\n'.join(constants))
insert('BRIGHTNESS_LEVELS', ',\n'.join(levels))
insert('VALIDATION', part(pk, 'std::optional<int> CurrentOf(', '\n} // namespace\n\nstatic void DecideProfile('))
insert('EDITOR_CODE', part(pk, 'std::string ScanName(',
                           '\n} // namespace\n\nCProfilesSettings& CProfilesSettings::GetInstance()'))
Path(sys.argv[2]).write_text(src, encoding='utf-8')
