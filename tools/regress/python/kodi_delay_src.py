# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# kodi_delay_src.py <settings.xml> <Settings.h> <PythonInvoker.cpp>: in Kodi's source, "Fast name lookups for add-ons"
# (network.hadesaddonlookup): a boolean of System > Internet access at the Expert level, on by default (what
# Python3-9927 does); its constant in Settings.h; and CPythonInvoker::onInitialization(), which runs as the
# interpreter of an add-on starts, before the add-on, setting the delay 0 (KODI::PYTHON::SetResolutionDelay(0)) when it
# is off, and only then. Prints "ok:"/"FAIL:" lines and "<n> failed".
import re
import sys
import xml.etree.ElementTree as ET

XML, HEADER, INVOKER = sys.argv[1:4]
failures = 0


def check(ok, what):
    global failures
    print('%s: %s' % ('ok' if ok else 'FAIL', what))
    failures += not ok


root = ET.parse(XML).getroot()
cat = root.find(".//category[@id='network']")
s = cat.find(".//setting[@id='network.hadesaddonlookup']") if cat is not None else None
check(s is not None and s.get('type') == 'boolean' and s.findtext('default') == 'true' and s.findtext('level') == '3'
      and s.find('control') is not None and s.find('control').get('type') == 'toggle',
      'network.hadesaddonlookup: a toggle of System > Internet access, Expert, on by default')

h = open(HEADER, encoding='utf-8').read()
check(re.search(r'SETTING_NETWORK_HADESADDONLOOKUP = "network\.hadesaddonlookup";', h) is not None,
      'CSettings::SETTING_NETWORK_HADESADDONLOOKUP is network.hadesaddonlookup')

c = open(INVOKER, encoding='utf-8').read()
start = c.find('void CPythonInvoker::onInitialization()')
body = c[start:c.index('\n}\n', start)] if start >= 0 else ''
call = re.search(r'if \(settings && !settings->GetBool\(CSettings::SETTING_NETWORK_HADESADDONLOOKUP\) &&\s*'
                 r'!KODI::PYTHON::SetResolutionDelay\(0\)\)', body)
check(call is not None and body.count('SetResolutionDelay(') == 1
      and '#include "interfaces/python/HadesResolutionDelay.h"' in c,
      'CPythonInvoker::onInitialization(): SetResolutionDelay(0) when the setting is off, and nothing else')

print('%d failed' % failures)
sys.exit(1 if failures else 0)
