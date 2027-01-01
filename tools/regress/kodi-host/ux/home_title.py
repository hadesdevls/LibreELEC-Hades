#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""home_title.py <Kodi source>: what the menu of an item says on top of it, so that it is known which one it is of
(windows/HomeTitle.*). Each of the changes listed below must make the same checks fail."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from with_changes import run  # noqa: E402

HEAD, CODE = 'windows/HomeTitle.h', 'windows/HomeTitle.cpp'
CHANGES = tuple((CODE, old, new) for old, new in (
    ('said.picture.empty() && !picture.empty() &&', '!picture.empty() &&'),
    (' && !picture.starts_with("Default")', ''),
    ('return tag.HasYear() ? ', 'return true ? '),
    ('if (tag.m_iEpisode > 0)', 'if (true)'),
    ('tag.m_iSeason >= 0', 'true'),
    ('{}×{:02}', '{}×{}'),
    ('  else if (tag.m_type == MediaTypeSeason)\n    said.over = tag.m_strShowTitle;\n', ''),
    ('if (tag.m_type != "actor")', 'if (true)'),
    ('{"poster", "season.poster", "tvshow.poster", "set.poster"}', '{"poster"}'),
    ('resume.IsPartWay() && resume.totalTimeInSeconds', 'resume.totalTimeInSeconds'),
    ('if (item.IsParentFolder())', 'if (false)'),
    ('if (said.title.empty())\n    said.title = item.GetLabel();', ''),
    ('if (said.over == said.title)', 'if (false)'),
    ('{"thumb", "icon"}', '{"thumb"}'),
    ('tag.GetYear() > 0 ? std::to_string(tag.GetYear()) : ""', 'std::to_string(tag.GetYear())'),
    ('said.line = tag.GetAlbum();', ''),
    ('tag.GetAlbumArtistString()', 'tag.GetArtistString()'),
    ('StringUtils::Join(tag.m_artist, ", ")', '""'),
    ('else if (item.HasMusicInfoTag())', 'else if (false)')))

run((HEAD, CODE), CHANGES, Path(__file__).with_name('home_title_test.cpp'))
