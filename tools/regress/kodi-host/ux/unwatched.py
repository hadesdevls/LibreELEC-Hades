#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""unwatched.py <Kodi source>: what a phone is told, and shown, of a video that nobody has watched.

"Show information for unwatched items" says it for the TV: here Kodi's own code for its lists (guilib/guiinfo/
VideoGUIInfo.cpp and FileItem.cpp) stands beside that of the phone (video/UnwatchedInfo.cpp and network/hadesweb/
WebLibrary.cpp), over the same films and episodes. Each of the changes listed below must be seen."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import re
import subprocess
import sys
import tempfile

PHONE, RULE = 'network/hadesweb/WebLibrary.cpp', 'video/UnwatchedInfo.cpp'
CHANGES = (
    (RULE, 'if (tag.GetPlayCount() > 0)\n    return false;', ''),
    (RULE, 'tag.GetPlayCount() <= 0 &&', ''),
    (RULE, 'return tag.m_type == MediaTypeEpisode && tag', 'return tag'),
    (RULE, 'if (tag.m_type == MediaTypeMovie)\n    return !Shows(CSettings::VIDEOLIBRARY_PLOTS_SHOW_UNWATCHED_MOVIES);\n', ''),
    (RULE, 'return !Shows(CSettings::VIDEOLIBRARY_PLOTS_SHOW_UNWATCHED_MOVIES)',
     'return !Shows(CSettings::VIDEOLIBRARY_PLOTS_SHOW_UNWATCHED_TVSHOWEPISODES)'),
    (RULE, '!Shows(CSettings::VIDEOLIBRARY_PLOTS_SHOW_UNWATCHED_TVSHOWEPISODES)',
     '!Shows(CSettings::VIDEOLIBRARY_THUMB_SHOW_UNWATCHED_EPISODE)'),
    (RULE, '!Shows(CSettings::VIDEOLIBRARY_THUMB_SHOW_UNWATCHED_EPISODE)',
     '!Shows(CSettings::VIDEOLIBRARY_PLOTS_SHOW_UNWATCHED_TVSHOWEPISODES)'),
    (RULE, '!setting || ', ''),
    (PHONE, 'later ? (wide ? LATER_WIDE : LATER) : !wide', '!wide'),
    (PHONE, 'wide ? LATER_WIDE : LATER', 'LATER'),
    (PHONE, 'art == item.GetArt("thumb") || art == item.GetArt("icon")', 'art == item.GetArt("icon")'),
    (PHONE, 'art == item.GetArt("thumb") || art == item.GetArt("icon")', 'art == item.GetArt("thumb")'),
    (PHONE, '!(later && (art ==', '!((art =='),
    (PHONE, '"/later" : ""', '"" : ""'),
    (PHONE, '!plot.empty() && KODI::VIDEO::HidesPlot(tag) ? ', 'false ? '),
    (PHONE, '!plot.empty() && KODI::VIDEO::HidesPlot(tag)', 'KODI::VIDEO::HidesPlot(tag)'),
    (PHONE, 'return source == LibraryPage::PLOT && KODI', 'return KODI'),
    (PHONE, 'return source == LibraryPage::PLOT && KODI::VIDEO::HidesPlot(*item.GetVideoInfoTag());', 'return false;'),
    (PHONE, '''              if (!keptBack(source, *item))
                add(item);''', '              add(item);'),
    (PHONE, '''              if (!keptBack(source, *items[i]))
              {''', '              {'),
)


def cut(text, begin, end):
    """The piece of a source from `begin` to `end`, both in it, which has to be there once."""
    if text.count(begin) != 1:
        raise ValueError(f'expected once: {begin!r}')
    start = text.index(begin)
    return text[start:text.index(end, start) + len(end)]


def pieces(xbmc, change=None):
    texts = {name: (xbmc / name).read_text(encoding='utf-8') for name in (PHONE, RULE)}
    if change:
        if texts[change[0]].count(change[1]) != 1:
            raise ValueError(f'{change[0]}: expected once: {change[1]!r}')
        texts[change[0]] = texts[change[0]].replace(change[1], change[2])
    phone = texts[PHONE]
    tv = (xbmc / 'guilib/guiinfo/VideoGUIInfo.cpp').read_text(encoding='utf-8')
    return {
        'rule.inc': re.sub(r'^#include .*\n', '', texts[RULE], flags=re.M),
        'phone.inc': '\n'.join(cut(phone, begin, '\n}\n') for begin in (
            'std::string NameOf(const CFileItem& item)\n', 'std::string Art(const CFileItem& item, bool wide)\n',
            'std::string Plot(const CVideoInfoTag& tag)\n', 'std::string PictureName(const CFileItem& item)\n')) +
        cut(phone, '        const auto keptBack = ', '};\n'),
        'tv.inc': 'std::string TvPlot(const CVideoInfoTag* tag)\n{\n  std::string value;\n  switch (1)\n  {\n    ' +
        cut(tv, 'case LISTITEM_PLOT:', 'return true;\n      }\n').replace('LISTITEM_PLOT', '1').replace('return true', 'return value') +
        '  }\n  return value;\n}\n' +
        cut((xbmc / 'FileItem.cpp').read_text(encoding='utf-8'), 'std::string CFileItem::GetThumbHideIfUnwatched(', '\n}\n'),
    }, phone


def places(xbmc, phone):
    """Nothing of the phone reads a story, or a picture, by another way; and the search asks at both of its reads."""
    wrong = []
    art = cut(phone, 'std::string Art(const CFileItem& item, bool wide)\n', '\n}\n')
    plot = cut(phone, 'std::string Plot(const CVideoInfoTag& tag)\n', '\n}\n')
    for name in sorted((xbmc / 'network/hadesweb').glob('*.cpp')):
        text = name.read_text(encoding='utf-8') if name.name != 'WebLibrary.cpp' else phone.replace(art, '').replace(plot, '')
        # (that there is one, which is all that this says)
        text = text.replace('if (!tag.m_strPlot.empty() || !tag.m_strPlotOutline.empty())', '')
        wrong += [f'{name.name}: {got}' for got in re.findall(r'm_strPlot\w*|\bGetArt\(|m_strTagLine|GetThumbHideIfUnwatched', text)]
    if phone.count('if (!keptBack(source, *item') != 2:
        wrong.append('the search tells what the TV keeps back')
    return wrong


def run(xbmc, change=None):
    texts, phone = pieces(xbmc, change)
    wrong = places(xbmc, phone)
    with tempfile.TemporaryDirectory() as folder:
        for name, text in texts.items():
            (Path(folder) / name).write_text(text, encoding='utf-8')
        subprocess.run(['g++', '-std=c++20', '-O0', '-w', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-I', folder,
                        '-I', xbmc / 'network/hadesweb', Path(__file__).with_suffix('.cpp'), '-o', f'{folder}/test'], check=True)
        got = subprocess.run([f'{folder}/test'], capture_output=True, text=True, timeout=60)
    return got.returncode or bool(wrong), '\n'.join([*wrong, got.stdout + got.stderr])


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve() / 'xbmc'
    failed, said = run(root)
    print(said.strip())
    with ThreadPoolExecutor(int(os.environ.get('REGRESS_JOBS', '4'))) as pool:
        caught = list(pool.map(lambda change: bool(run(root, change)[0]), CHANGES))
    for change, how in zip(CHANGES, caught):
        if not how:
            print('Not caught:', change, file=sys.stderr)
    print(f'Changes caught: {sum(caught)}/{len(caught)}')
    sys.exit(failed or not all(caught))
