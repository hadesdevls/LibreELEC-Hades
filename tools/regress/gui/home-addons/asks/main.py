# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""A made-up script that has the list on screen read again, and waits until it is.

Where the list is of another add-on, Kodi needs Python to read it while this one waits. It leaves "done" in
special://temp/script.hades.asks.log, if it gets that far.
"""

import xbmc
import xbmcvfs

xbmc.executebuiltin('Container.Refresh', True)
with open(xbmcvfs.translatePath('special://temp/script.hades.asks.log'), 'a', encoding='utf-8') as file:
    file.write('done\n')
