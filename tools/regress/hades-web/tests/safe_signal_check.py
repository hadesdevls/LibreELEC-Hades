# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# The safe picture (xbmc/settings/HadesSafeSignal.h) against the settings that Kodi has: every one that may leave the
# screen black (SettingsList.h) is in it, or is said to be left alone, and each value is one that its setting takes.
# Usage: safe_signal_check.py <the source of Kodi>
import re
import sys
import xml.etree.ElementTree as ElementTree

read = lambda path: open('%s/%s' % (sys.argv[1], path), encoding='utf-8').read()
failed = checks = 0


def check(good, what):
    global failed, checks
    checks += 1
    if not good:
        failed += 1
        print('FAIL: safe: ' + what)


def block(text, name):
    return re.search(name + r'\{(.*?)\n\};', text, re.S)[1]


header, black = read('xbmc/settings/HadesSafeSignal.h'), read('xbmc/network/hadesweb/SettingsList.h')
mode = re.search(r'SCREEN_MODE = "([^"]+)"', header)[1]
values = [(name or mode, value) for name, value in re.findall(r'Value\{(?:"([^"]+)"|SCREEN_MODE), "([^"]*)"\}', block(header, 'VALUES'))]
left = re.findall(r'"([^"]+)"', block(header, 'NOT_TOUCHED'))
may = [x for name in ('MAY_GO_BLACK', 'TRIED_AT_THE_TV') for x in re.findall(r'"([^"]+)"', block(black, name))]
check(len(values) > 40 and len(may) > 40, '%d values and %d settings read' % (len(values), len(may)))
check(len({name for name, _ in values}) == len(values) and values[-1][0] == mode, 'each one once, and the mode at the end')
for name in may:
    check((name in dict(values)) != (name in left), name + ' may leave the screen black: it is in one of the two lists')
known = {x.get('id'): x for x in ElementTree.fromstring(read('system/settings/settings.xml')).iter('setting')}
for name, value in values:
    one = known.get(name)
    if one is None:
        check(False, 'there is no ' + name)
        continue
    kind, options = one.get('type'), [x.text for x in one.iter('option')]
    least, most = one.findtext('constraints/minimum'), one.findtext('constraints/maximum')
    good = value in ('true', 'false') if kind == 'boolean' else kind != 'integer' or value.isdigit() and \
        (not options or value in options) and (least is None or int(least) <= int(value) <= int(most))
    check(good, '%s (%s) does not take "%s"' % (name, kind, value))
# (as CDisplaySettings writes a mode: width, height, rate, "p", and what it is of 3D)
check(re.fullmatch(r'0192001080060\.00000pstd', dict(values)[mode]) and
      '"{:05}{:05}{:09.5f}{}"' in read('xbmc/settings/DisplaySettings.cpp'),
      'the mode is not written as Kodi writes it')
print(('PASSED' if not failed else 'FAILED') + ': %d failed of %d checks' % (failed, checks))
sys.exit(failed != 0)
