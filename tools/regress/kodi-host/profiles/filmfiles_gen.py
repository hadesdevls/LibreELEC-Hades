#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""Exercise the player and window system's actual film choices with in-memory files."""
from pathlib import Path
import sys

root = Path(sys.argv[1]) / 'xbmc'
src = Path(__file__).with_name('filmfiles_test.cpp').read_text(encoding='utf-8')


def extract(text, start, stop):
    assert text.count(start) == 1 and text.count(stop) == 1, (start, stop)
    return text[text.index(start):text.index(stop)].rstrip()


def insert(label, text):
    global src
    marker = '// ' + label
    assert src.count(marker) == 1
    src = src.replace(marker, text)


sp = (root / 'filesystem/SpecialProtocol.cpp').read_text(encoding='utf-8')
pk = (root / 'settings/HadesProfilesKodi.cpp').read_text(encoding='utf-8')
kh = (root / 'settings/HadesProfilesKodi.h').read_text(encoding='utf-8')
ws = (root / 'windowing/gbm/WinSystemGbmGLESContext.cpp').read_text(encoding='utf-8')
directory = extract(sp, 'std::atomic<std::shared_ptr<const std::string>> g_profileDirectory;',
                    'void CSpecialProtocol::SetXBMCPath(')
insert('PROFILE_DIRECTORY', 'namespace\n{\n' + directory)
store = (root / 'cores/VideoPlayer/FilmChoiceFile.h').read_text(encoding='utf-8')
insert('FILE_STORE', store[store.index('namespace KODI::FILMMEMORY'):].rstrip())
insert('PICTURE_STORE', extract(kh, 'void FileOpened(', 'void DecideFor(')
       + '\nnamespace COMPARE\n{\n' + extract(kh, 'enum class Begun', 'bool Keep(bool second);')
       + '\nbool Keep(bool second);\n}'
       + '\n' + extract(kh, 'namespace TRIAL\n{', '//! The profiles for whoever edits them elsewhere')
       + '\n' + extract(pk, 'std::mutex g_lock;', 'std::shared_ptr<CSettings> SettingsNow(')
       + '\n' + extract(pk, 'static void DecideProfile(', 'std::shared_ptr<const Decision> DecisionOf(')
       + '\n' + pk[pk.index('namespace TRIAL\n{'):pk.index('} // namespace TRIAL')] + '}')
output = extract(ws, 'std::mutex g_dvMemoryLock;', '// Hades: the demuxer found HDR10+ metadata')
output += '\n' + extract(ws, 'void DVBRIDGE::FileOpened(', 'DVBRIDGE::ChoiceSource DVBRIDGE::ChoiceSourceNow(')
policy = (root / 'cores/VideoPlayer/DVDCodecs/Video/DVPlaybackPolicy.h').read_text(encoding='utf-8')
choice = policy[policy.index('enum class OutputChoice\n'):]
insert('OUTPUT_CHOICE', choice[:choice.index('\n};') + 3])
insert('OUTPUT_STORE', output.replace('void DVBRIDGE::', 'void '))
insert('OPEN_STORES', 'const auto directory = CSpecialProtocol::ProfileDirectory();\n'
       '  D::FileOpened(key, directory);\n  P::FileOpened(key, directory, parent);')
Path(sys.argv[2]).write_text(src, encoding='utf-8')
