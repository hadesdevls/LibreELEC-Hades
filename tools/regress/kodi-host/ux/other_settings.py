#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""other_settings.py <Kodi source>: the settings of the skin and of the system in the search (windows/HomeSettings.*), and
that the window of the skin opens on the one that was chosen (windows/GUIWindowSkinSettings.*). Each of the changes listed
below must make the same checks fail."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from with_changes import run  # noqa: E402

HEAD, CODE, WINDOW_HEAD, WINDOW = ('windows/' + name for name in (
    'HomeSettings.h', 'HomeSettings.cpp', 'GUIWindowSkinSettings.h', 'GUIWindowSkinSettings.cpp'))
CHANGES = (
    (CODE, 'if (visible && !infos.EvaluateBool(visible, WINDOW_SKIN_SETTINGS))\n        continue;', ''),
    (CODE, 'infos.EvaluateBool(visible, WINDOW_SKIN_SETTINGS)', 'infos.EvaluateBool(visible, 0)'),
    (CODE, 'of > 0 ? where + BETWEEN + strings.Get(of) : where', 'where'),
    (CODE, 'help > 0 ? strings.Get(help) : std::string{}', 'std::string{}'),
    (CODE, 'list, page->IntAttribute("position")', 'list, 0'),
    (CODE, ' ||\n      !told.isArray()', ''),
    (CODE, 'if (value.isString())\n      return value.asString();', ''),
    (CODE, 'strings.GetAddonString(SYSTEM_ADDON, id)', 'strings.Get(id)'),
    (CODE, 'if (const std::string name = text(setting[part]); !name.empty())', 'if (const std::string name = text(setting[part]); true)'),
    (CODE, 'std::erase_if(settings, [](const OtherSetting& setting) { return setting.label.empty(); });', ''),
    (CODE, 'if (!at.starts_with(SYSTEM))\n    return false;', ''),
    (CODE, 'if (g_passwordManager.CheckMenuLock(WINDOW_SETTINGS_MENU))', 'if (true)'),
    (CODE, 'at.substr(SYSTEM.size())', 'at'),
    (CODE, 'at.substr(SKIN.size())', 'at'),
    (WINDOW, 'm_to->position + 1, 1', 'm_to->position, 1'),
    (WINDOW, 'control && control->CanFocus()', 'control != nullptr'),
    (WINDOW, 'there = over->IsVisible();', ''),
    (WINDOW, '&place.control) == 3', '&place.control) > 0'),
    (WINDOW, '    m_to.reset();\n    Place place;', '    Place place;'),
    (WINDOW, 'if (there || std::chrono::steady_clock::now() > m_to->until)', 'if (there)'),
    (WINDOW, 'if (there || std::chrono::steady_clock::now() > m_to->until)', 'if (true)'),
)

run((HEAD, CODE, WINDOW_HEAD, WINDOW), CHANGES, Path(__file__).with_name('other_settings_test.cpp'))
