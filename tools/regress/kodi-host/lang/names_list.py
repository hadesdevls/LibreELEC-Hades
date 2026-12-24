# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# names_list.py <Kodi tree>: CLangInfo::AddLanguages() as it is in xbmc/LangInfo.cpp, for lang/names_test.cpp
import pathlib
import sys

source = (pathlib.Path(sys.argv[1]) / 'xbmc/LangInfo.cpp').read_text(encoding='utf-8')
start = source.index('void CLangInfo::AddLanguages(')
print(source[start:source.index('\n}\n', start) + 3])
