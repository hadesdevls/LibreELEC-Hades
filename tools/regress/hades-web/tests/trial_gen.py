# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The values that are only tried in a video: Kodi's own functions (HadesProfilesKodi.cpp) with the files and the player
of memory of the test of the choices for a film (../kodi-host/profiles/filmfiles_test.cpp), and trial_test.inc.
  trial_gen.py files | trial_gen.py <tree of Kodi> <out.cpp>"""
import os
import subprocess
import sys

FILES = ['settings/HadesProfiles.h', 'settings/HadesProfileCompare.h', 'settings/HadesProfileTrial.h', 'settings/HadesProfilesKodi.h',
         'settings/HadesProfilesKodi.cpp', 'filesystem/SpecialProtocol.cpp', 'cores/VideoPlayer/FilmChoiceFile.h',
         'cores/VideoPlayer/DVDCodecs/Video/DVOutputMemory.h', 'cores/VideoPlayer/DVDCodecs/Video/DVPlaybackPolicy.h',
         'windowing/gbm/WinSystemGbmGLESContext.cpp']
if sys.argv[1] == 'files':
    print(*('xbmc/' + f for f in FILES))
    sys.exit()

here = os.path.dirname(os.path.abspath(__file__))
tree, out = sys.argv[1:3]
subprocess.run([sys.executable, '-B', os.path.join(here, '../../kodi-host/profiles/filmfiles_gen.py'), tree, out], check=True)
text = open(out, encoding='utf-8').read()
kodi = open(os.path.join(tree, 'xbmc/settings/HadesProfilesKodi.cpp'), encoding='utf-8').read()


def cut(source, start, stop):
    if source.count(start) != 1:
        raise ValueError(start)
    at = source.index(start)
    return source[at:source.index(stop, at)]


header = open(os.path.join(tree, 'xbmc/settings/HadesProfilesKodi.h'), encoding='utf-8').read()
# (Override() with who asks it as if there was another profile: CAsIf)
override = (cut(header, 'class CAsIf\n', '\n};\n') + '\n};\n' + cut(kodi, 'namespace\n{\nthread_local const Profile* t_asIf', '\n}\n') + '\n}\n' +
            cut(kodi, 'CAsIf::CAsIf(const Profile& profile)', 'std::optional<int> Override(') +
            cut(kodi, 'std::optional<int> Override(const char* setting, unsigned int video)', '\n}\n') + '\n}\n')
end = '// END_OF_PICTURE_STORE\n'
if text.count(end) != 1 or text.count('\nint main()\n') != 1:
    raise ValueError('the test of the choices for a film')
# (its own copy of Override(), which knows nothing of a trial, gives its place to the one of Kodi)
text = text.replace(cut(text, 'std::optional<int> Override(const char* setting, unsigned int video)\n{\n', '\n}\n') + '\n}\n', '')
text = text.replace(end, 'constexpr unsigned int SETTINGS_SAVED = std::numeric_limits<unsigned int>::max();\n' + override)
text = ('#pragma GCC diagnostic ignored "-Wunused-function"\n#include <limits>\n' + text[:text.index('\nint main()\n')] + '\n' +
        open(os.path.join(here, 'trial_test.inc'), encoding='utf-8').read())
open(out, 'w', encoding='utf-8').write(text)
