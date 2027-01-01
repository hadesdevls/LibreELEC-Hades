#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""lyrics.py <Kodi source>: the lyrics that a song carries (music/HadesLyrics.*): read, in time and in lines of the screen.

Each of the changes listed below must make the same checks fail."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from with_changes import run  # noqa: E402

HEAD, CODE = 'music/HadesLyrics.h', 'music/HadesLyrics.cpp'
CHANGES = tuple((CODE, old, new) for old, new in (
    ('text.substr(end).starts_with("\\r\\n") ? end + 2', 'false ? end + 2'),
    ('text.find_first_of("\\r\\n")', "text.find('\\n')"),
    ('if (text.size() > LONGEST)', 'if (false)'),
    ('parts[1] < 60 ? ', 'true ? '),
    ('for (; digits < 3; ++digits)', 'for (; false; ++digits)'),
    ('if (++digits > 4)', 'if (++digits > 40)'),
    (' || part == 2)', ' || part == 3)'),
    ("letter != '.' && letter != ':'", "letter != '.'"),
    ('lyrics.timed = timed.size() > 1;', 'lyrics.timed = !timed.empty();'),
    ('std::max(0, line.at - offset)', 'std::max(0, line.at + offset)'),
    ('std::max(0, line.at - offset)', 'line.at - offset'),
    ('std::clamp(std::atoi(number.c_str()), -60000, 60000)', 'std::atoi(number.c_str())'),
    ('std::ranges::stable_sort(timed, {}, &Line::at);', ''),
    ('Trim(WithoutWordTimes(line))', 'Trim(line)'),
    ('Time(text.substr(at + 1, end - at - 1)) >= 0', 'true'),
    ('close + 1 == line.size() &&', 'true &&'),
    ('std::islower(static_cast<unsigned char>(inside[0]))', 'true'),
    ('if (said && times.empty() && line.empty())\n      continue;', ''),
    ('|| (!lines.empty() && !lines.back().text.empty())', '|| true'),
    ('  while (!lines.empty() && lines.back().text.empty())\n    lines.pop_back();', ''),
    ('std::ranges::upper_bound', 'std::ranges::lower_bound'),
    ('if (!lyrics.timed)\n    return -1;', ''),
    ('if (!row.empty() && measure(more) > width)', 'if (measure(more) > width)'),
    ('while (at < text.size() && measure(text) > width)', 'while (false)'),
    ('if (!rows[row].text.empty())', 'if (true)'),
    ('      return row;\n  return from;', '      return row;\n  return way > 0 ? static_cast<int>(rows.size()) - 1 : 0;'),
    ('song.GetStartOffset() > 0 ||\n', '\n'),
    ('song.HasPVRChannelInfoTag() || ', ''),
    ('URIUtils::IsInternetStream(path)', 'false'),
    ('known.empty() ? song.GetDynPath() : known', 'song.GetDynPath()'),
    ('text.starts_with("\\xFF\\xFE")', 'false'),
    ('text.starts_with("\\xEF\\xBB\\xBF")', 'false'),
    ('data.size() > LONGEST)', 'false)'),
    ('if (known->path == path)\n      return known->text;', ''),
    ('text.empty() || (!own.empty() && Read(own).timed)', 'text.empty()'),
    ('text.empty() || (!own.empty() && Read(own).timed)', 'true'),
    ('        if (known->path == path)\n          known->text = std::move(text);', '        known->text = std::move(text);'),
    ('if (path.empty())\n    return own;', 'if (path.empty())\n    return {};'),
    ('if (loader && loader->Load(path, tag, nullptr))', 'if (false)')))

run((HEAD, CODE), CHANGES, Path(__file__).with_name('lyrics_test.cpp'))
