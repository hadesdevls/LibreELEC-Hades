# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2027 LibreELEC Hades
#
# cleaner_gen.py <Kodi tree> <file>: what xbmc/TextureCache.cpp does to clean the images that nothing uses, for
# cleaner_test.cpp, where a minute is the time that the test says
import os
import re
import sys

tree, out = sys.argv[1:3]
with open(os.path.join(tree, 'xbmc/TextureCache.cpp'), encoding='utf8') as f:
    text = f.read()
said = ''
for name in ('Initialize', 'Deinitialize', 'CleanAllUnusedImages', 'CleanAllUnusedImagesJob', 'CleanTimer', 'ClearUnusedImage', 'ScanOldestCache'):
    found = re.search(r'^[\w:<> ]*CTextureCache::%s\(' % name, text, re.M)
    if found:
        said += text[found.start():text.index('\n}\n', found.start()) + 3] + '\n'
if said.count('m_cleanTimer.Start(60s)') != 1:
    sys.exit('cleaner_gen: the first cleaning is not after a minute')
with open(out, 'w', encoding='utf8') as f:
    f.write(said.replace('m_cleanTimer.Start(60s)', 'm_cleanTimer.Start(g_minute)'))
