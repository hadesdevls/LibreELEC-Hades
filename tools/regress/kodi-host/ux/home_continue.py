#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Continue watching: what is noted of the videos of add-ons, driven as the player, the add-ons and the user do it, and the
changes of the code that these checks are to see."""

from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from home_sources import build

HOME = 'windows/HomeContinue.cpp'
CHANGES = {
    'a video noted meanwhile takes an old answer': [('it->second.when != video.when || ', '')],
    'one that changed in that second takes it too': [(' || it->second.state != video.state)', ')')],
    'the notes are held while the database is asked': [
        ('  Kept notes = NotesNow();\n', '  std::unique_lock held(g_section);\n  Kept notes = Read();\n')],
    'what the database says is not looked at': [('    notes = Refreshed(Ask(notes.videos, database));', '    ;')],
    'a video that its add-on runs is lost': [('WhatBecame(state == State::LEFT, !video.runs,', 'WhatBecame(state == State::LEFT, true,')],
    'the videos of a locked profile are listed': [('if (AddonsAllowed() && !VideosLocked())\n    for', 'if (AddonsAllowed())\n    for')],
    'and their next episode looked for': [('if (!AddonsAllowed() || VideosLocked())', 'if (!AddonsAllowed())')],
    'a video of an add-on that is off is listed': [('!AddonIsThere(std::string(PluginId(url))) ||\n', '\n')],
    'a video of a locked source is listed': [('          !FolderUnlocked(url))\n        continue;', '          false)\n        continue;')],
    'the choice of the library alone is not kept': [('played.HasProperty(IS_TRAILER) || !AddonsAllowed())', 'played.HasProperty(IS_TRAILER))')],
    'a live channel is noted': [('  if (played.IsLiveTV() || played.HasProperty(IS_TRAILER)', '  if (played.HasProperty(IS_TRAILER)')],
    'a trailer is noted': [('  if (!WorthKeeping(mark.totalTimeInSeconds, series))\n    return;\n', '')],
    'a film that was seen stays': [('                    [&](const Video& other) { return TitleKey(*other.item) == title; });\n      Write(',
                                    '                    [&](const Video&) { return title.empty(); });\n      Write(')],
    'any add-on can say what comes next': [('  if (PluginId(url) != addon || url.size() > MAX_ADDRESS)\n    return;\n\n  Video video;',
                                          '  if (url.size() > MAX_ADDRESS)\n    return;\n\n  Video video;')],
    'the next one of another series is taken': [(' &&\n        TitleKey(*told->item) == TitleKey(*video.item))', ')')],
    'what was told is kept for the next video': [('  g_launch = std::move(launch);\n  g_told.reset();', '  g_launch = std::move(launch);')],
    'the folder is not kept': [('    launch.folder = folder;\n', '    ;\n')],
    'the folder of another add-on is': [(' &&\n      PluginId(folder) == PluginId(url))\n    launch', ')\n    launch')],
    'an episode in no window has no folder': [('        video.folder = other.folder;\n', '        ;\n')],
    'a folder that fails is tried for ever': [('video.tries < MAX_TRIES', 'true')],
    'a found episode forgets its series': [('    tag.SetShowTitle(last.m_strShowTitle);\n', '    ;\n')],
    'and its pictures': [('        video.item->SetArt(type, image);\n  video.runs', '        ;\n  video.runs')],
    'what was taken out comes back by itself': [('  notes.hidden.insert_or_assign(TitleKey(item), Now());\n', '')],
    'the notes grow for ever': [('    notes.videos.resize(MAX_KEPT);', '    ;')],
    'the lists are not told': [('  g_finished = std::ranges::any_of(notes.videos, IsUnfinished);\n  RenewContinue();',
                              '  g_finished = std::ranges::any_of(notes.videos, IsUnfinished);')],
    'a long trailer is noted': [(' || played.HasProperty(IS_TRAILER)', '')],
    'the one before is lost when another is chosen': [('  else if (g_launch)\n    g_before', '  else if (false)\n    g_before')],
    'what was told of it too': [('auto& told = former ? g_before->told : g_told;', 'auto& told = g_told;')],
    'an episode is only what the player says': [(' && IsSeries(*AsChosen(playing).item->GetVideoInfoTag());', ' && false;')],
    'what another series comes with is offered': [(' ||\n      TitleKey(*g_told->item) != TitleKey(*known.item))\n    return nullptr;', ')\n    return nullptr;')],
    'the next one does not say where it was': [('    item->SetProperty("Continue.Folder", own);\n', '    ;\n')],
    'nor how it is played': [('  item->SetProperty("Continue.Runs", video.runs);\n', '')],
    'the folder of the others is not looked at': [('        known.folder = other.folder;\n', '        ;\n')],
    'one that was found is not kept': [('    g_told = NextOf(AsChosen(playing), next);', '    ;')],
    'a row does not know what is old': [('row < whens.size())\n', 'row > whens.size())\n')],
    'what is old is gone from the list': [('    whens.push_back(candidates[index].when);\n  }\n',
                                          '    whens.push_back(candidates[index].when);\n  }\n'
                                          '  items.resize(InTheRow(whens, Now(), 183));\n')],
    'the days are always those of before': [('InTheRow(whens, Now(), days)', 'InTheRow(whens, Now(), days + 183 - days)')],
    'notes that do not fit are not written': [('    notes.videos.resize(notes.videos.size() * 3 / 4);\n', '    return;\n')],
    'a list without an end': [('InOrder(candidates, MAX_CONTINUE)', 'InOrder(candidates, 1000)')],
    'forgetting leaves them there': [('  notes.videos.clear();\n', '')],
}

if __name__ == '__main__':
    windows = Path(sys.argv[1]).resolve() / 'xbmc/windows'
    with tempfile.TemporaryDirectory() as folder:
        done = subprocess.run([build(windows, Path(folder), program='home_continue')], timeout=60)
    if done.returncode or '--quick' in sys.argv:
        sys.exit(done.returncode)
    missed = []
    for name, edits in CHANGES.items():
        with tempfile.TemporaryDirectory() as folder:
            exe = build(windows, Path(folder), {HOME: edits}, program='home_continue')
            try:
                if subprocess.run([exe], timeout=60, capture_output=True).returncode == 0:
                    missed.append(name)
            except subprocess.TimeoutExpired:
                pass
    for name in missed:
        print('NOT SEEN: ' + name)
    print(f'Changes caught: {len(CHANGES) - len(missed)}/{len(CHANGES)}')
    sys.exit(1 if missed else 0)
