#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""home_page.py <Kodi source>: the page of a series, a person or a collection, with a small library in memory.

windows/HomePages.*, windows/GUIWindowHadesPage.* and windows/HomeNext.h of the source. Each of the changes listed below
must make the same checks fail."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import re
import shutil
import subprocess
import sys
import tempfile

NEXT, PAGES, LISTS, WINDOW = ('windows/' + name for name in ('HomeNext.h', 'HomePages.h', 'HomePages.cpp', 'GUIWindowHadesPage.cpp'))
FILES = (NEXT, PAGES, LISTS, WINDOW, 'windows/GUIWindowHadesPage.h')
CHANGES = (
    (NEXT, 'if (auto going = GoingOn(videos); !going.empty())', 'if (auto going = GoingOn(videos); false)'),
    (NEXT, 'std::tuple(video.season <= 0, video.season, video.episode)', 'std::tuple(video.season, video.episode)'),
    (NEXT, '(unseen->season > 0 || first->season <= 0)', 'true'),
    (NEXT, 'std::ranges::any_of(videos, &Seen::seen) ? Why::NEXT', 'false ? Why::NEXT'),
    (PAGES, 'series != id && !shared.empty()', '!shared.empty()'),
    (PAGES, 'series != id && !shared.empty()', 'series != id'),
    (PAGES, 'own->second.size() + theirs.size() - shared.size()', 'own->second.size()'),
    (PAGES, 'i < found.size() && i < limit', 'i < found.size()'),
    (WINDOW, 'if (message.GetNumStringParams() > 0 && !message.GetStringParam(0).empty())',
     'if (message.GetNumStringParams() > 0 && PageOfUrl(message.GetStringParam(0)).of != PageOf::NOTHING)'),
    (PAGES, 'if (count > each)', 'if (count >= each)'),
    (PAGES, 'std::min(from + each, count) - 1', 'from + each - 1'),
    (PAGES, 'of == PageOf::PERSON ? name == other.name : id == other.id', 'id == other.id'),
    (LISTS, "rest[end] == '/' &&\n                 (end + 1 == rest.size() || rest[end + 1] == '?')", "rest[end] == '/'"),
    (LISTS, 'kind == KINDS.end() || kind == KINDS.begin()', 'kind == KINDS.end()'),
    (LISTS, 'number <= 0, number', 'number < 0, number'),
    (LISTS, '    items.Sort(SortBy::EPISODE_NUMBER, SortOrder::ASCENDING);\n', ''),
    (LISTS, 'if (tag.m_type == "actor")', 'if (false)'),
    (LISTS, '!item.IsFolder() || ', ''),
    (LISTS, '!URIUtils::IsVideoDb(item.GetPath()) || ', ''),
    (LISTS, 'if (VideosLocked() || ', 'if ('),
    (LISTS, 'ActiveProfile() >= 0 && ', ''),
    (LISTS, 'skin->HasSkinFile("HadesPage.xml") &&\n', '\n'),
    (LISTS, ' &&\n         !skin->GetBool(skin->TranslateBool("hades_plain_lists"))', ''),
    (LISTS, '  if (count)\n  {\n    item->SetProperty("Page.Line"', '  {\n    item->SetProperty("Page.Line"'),
    (LISTS, 'return left > 0 ? ', 'return left >= 0 ? '),
    (WINDOW, 'if (page == m_page)\n      return true;', 'if (false)\n      return true;'),
    (WINDOW, ' || (!m_filled && list->GetCondition(CONTAINER_ISUPDATING, 0))', ''),
    (WINDOW, '      m_before.erase(m_before.begin());\n', '      ;\n'),
    (WINDOW, 'm_season, focus, Selected(focus)', 'm_season, 0, Selected(focus)'),
    (WINDOW, 'm_season, focus, Selected(focus)', 'm_season, focus, -1'),
    (WINDOW, 'm_season, focus, Selected(focus)', '-1, focus, Selected(focus)'),
    (WINDOW, '    if (place.from)\n      CGUIDialogVideoInfo::ShowFor(*place.from);\n', ''),
    (WINDOW, '  if (went && from)\n    CGUIDialogVideoInfo::ShowFor(*from);\n', ''),
    (WINDOW, '        m_focus = ID_WATCH;\n        m_item = -1;\n', ''),
    (WINDOW, ' && ActiveProfile() == m_profile', ''),
    (WINDOW, '      m_follow = true;\n', '      ;\n'),
    (WINDOW, '    m_focus = 0;\n    m_follow = false;\n', '    m_focus = 0;\n'),
    (WINDOW, '    m_focus = 0;\n    m_follow = false;\n', '    m_follow = false;\n'),
    (WINDOW, 'if (head && !*head)', 'if (false)'),
    (WINDOW, 'if (!next && !Filled(ID_NEXT))\n      return;', ''),
    (WINDOW, 'Clock::now() - m_moved >= SETTLED', 'true'),
    (WINDOW, 'focused->GetVideoInfoTag()->m_iSeason == m_season)\n    m_waits = false;', 'false)\n    m_waits = false;'),
    (WINDOW, ': next >= 0 ? next : std::max(unseen, 0);', ': std::max(unseen, 0);'),
    (WINDOW, ': next >= 0 ? next : std::max(unseen, 0);', ': std::max(next, 0);'),
    (WINDOW, '  if (list->HasFocus())\n    Select(ID_EPISODES', '  if (false)\n    Select(ID_EPISODES'),
    (WINDOW, 'if (count != m_stretches)', 'if (!m_stretches)'),
    (WINDOW, 'GetFocusedControlID() != ID_EPISODES || ', ''),
    (WINDOW, 'if (first < 0 && !IsSeen(*item))\n      first = i;', ''),
    (WINDOW, '    items[first]->SetStartOffset(STARTOFFSET_RESUME);\n', '    ;\n'),
    (WINDOW, 'message.GetParam1() == GUI_MSG_WINDOW_RESET && !IsActive()', 'false'),
    (WINDOW, '      CServiceBroker::GetGUI()->GetWindowManager().PreviousWindow();', '      ;'),
    (WINDOW, 'if (filled && !*filled)\n  {', 'if (false)\n  {'),
    (WINDOW, 'if (filled && GetFirstFocusableControl(m_focus))', 'if (filled)'),
    (WINDOW, '  else if (const int button = FirstButton();\n', '  else if (const int button = 0;\n'),
    (WINDOW, 'if (std::exchange(m_point, false))\n    PointAtSeason();', ''),
    (WINDOW, '  m_page = place.page;\n  m_profile = profile;\n  m_again = std::move(place);\n', ''),
    (WINDOW, '  m_again = std::move(place);\n', ''),
    (WINDOW, '    place.season = m_season;\n', ''),
    (WINDOW, 'place.focus = m_focus ? m_focus : GetFocusedControlID();', 'place.focus = m_focus;'),
    (WINDOW, 'place.item = m_focus ? m_item : Selected(place.focus);', 'place.item = m_item;'),
    (WINDOW, '    place.next = m_next;\n', ''),
    (WINDOW, 'm_item >= 0 && m_focus != ID_EPISODES && ', 'm_item >= 0 && '),
    (WINDOW, '      m_next = place.next;\n', ''),
    (WINDOW, '      m_follow = place.next != 0;\n', ''),
    (WINDOW, '  m_again.reset();\n', ''),
    (WINDOW, 'left >= 0 ? left : next >= 0', 'next >= 0'),
    (WINDOW, ' || selected == m_placed)', ')'),
    (WINDOW, 'm_toNext || selected == m_placed', 'selected == m_placed'),
    (WINDOW, '    KeepEpisode();\n    m_before', '    m_before'),
    (WINDOW, 'std::move(from), 0, std::move(m_left)', 'std::move(from), 0'),
    (WINDOW, '  m_left = place.left;\n', ''),
    (WINDOW, '    KeepEpisode();\n    place.left', '    place.left'),
    (WINDOW, '    place.left = m_left;\n', ''),
    (WINDOW, '      m_left.erase(next->GetVideoInfoTag()->m_iSeason);\n', ''),
    (LISTS, 'item->SetArt("poster", database', 'item->SetArt("banner", database'),
)


def run(tree, change=None):
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        for name in FILES:
            text = (tree / 'xbmc' / name).read_text()
            if change and change[0] == name:
                if text.count(change[1]) != 1:
                    raise ValueError(f'{name}: expected once: {change[1]!r}')
                text = text.replace(change[1], change[2])
            text = re.sub(r'^#include ".*"$', '', text, flags=re.M).replace('std::chrono::steady_clock', 'TestClock')
            (work / Path(name).name).write_text(re.sub(r'^(private|protected):', 'public:', text, flags=re.M))
        poster, = re.findall(r'^std::string CVideoDatabase::GetPosterOf\(.*?^}$',
                             (tree / 'xbmc/video/VideoDatabase.cpp').read_text(), re.S | re.M)
        (work / 'poster.inc').write_text(poster + '\n')
        shutil.copy(Path(__file__).with_name('home_page.cpp'), work)
        subprocess.run(['g++', '-std=c++20', '-O1', '-w', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        '-I.', 'home_page.cpp', '-o', 'page'], check=True, cwd=work)
        try:
            return subprocess.run([work / 'page'], capture_output=True, text=True, timeout=60)
        except subprocess.TimeoutExpired:
            return subprocess.CompletedProcess([], 1, 'too long\n', '')


if __name__ == '__main__':
    tree = Path(sys.argv[1]).resolve()
    got = run(tree)
    print(got.stdout + got.stderr, end='')
    if got.returncode or '--quick' in sys.argv:
        sys.exit(got.returncode)
    with ThreadPoolExecutor(int(os.environ.get('REGRESS_JOBS', '4'))) as pool:
        caught = list(pool.map(lambda change: run(tree, change).returncode != 0, CHANGES))
    for change, how in zip(CHANGES, caught):
        if not how:
            print('NOT SEEN:', change)
    print(f'Changes caught: {sum(caught)}/{len(CHANGES)}')
    sys.exit(0 if all(caught) else 1)
