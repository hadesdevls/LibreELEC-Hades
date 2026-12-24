# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# The settings of Kodi as a table that core_test reads, one a line: section.category, id, type, control, level, label.
# And "tried" for the category of those that Kodi tries with the display when they are turned on (TRIED_SETTINGS).
# Usage: settings_table.py <the source of Kodi>
import re
import sys
import xml.etree.ElementTree as ElementTree

read = lambda path: open('%s/%s' % (sys.argv[1], path), encoding='utf-8').read()
for section in ElementTree.fromstring(read('system/settings/settings.xml')).iter('section'):
    for category in section.iter('category'):
        for setting in category.iter('setting'):
            control, level = setting.find('control'), setting.find('level')
            print('%s.%s' % (section.get('id'), category.get('id')), setting.get('id'), setting.get('type'),
                  '-' if control is None else control.get('type') or '-', '1' if level is None else level.text.strip(),
                  setting.get('label') or '-1')
names = dict(re.findall(r'constexpr auto (SETTING_\w+)\s*=\s*"([^"]+)";', read('xbmc/settings/Settings.h')))
tried = re.search(r'TRIED_SETTINGS\[\] = \{(.*?)\n\};', read('xbmc/windowing/gbm/WinSystemGbm.cpp'), re.S)[1]
for name in re.findall(r'CSettings::(SETTING_\w+)', tried):
    print('tried', names[name], '-', '-', '4', '-1')
