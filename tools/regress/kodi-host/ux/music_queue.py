#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""music_queue.py <Kodi source>: the sheet beside the cover of a song (music/HadesQueue.*): its parts, what is left of the
queue, what can be done with a song of it and which rows are looked for first.

Each of the changes listed below must make the same checks fail."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from with_changes import run  # noqa: E402

HEAD, CODE = 'music/HadesQueue.h', 'music/HadesQueue.cpp'
CHANGES = tuple((CODE, old, new) for old, new in (
    ('  if (at == parts.end())\n    return Nearest(parts, from);\n', '  if (at == parts.end())\n    return from;\n'),
    ('at == parts.begin() ? from', 'at == parts.begin() ? parts.back()'),
    ('at + 1 == parts.end() ? from', 'at + 1 == parts.end() ? parts.front()'),
    ('if (way < 0)', 'if (way > 0)'),
    ('parts.empty() || ', ''),
    ('? Part::SONGS : parts.front()', '? Part::SONGS : wanted'),
    ('? Part::SONGS : parts.front()', '? wanted : parts.front()'),
    ('playing < 0 ? 0 : playing + 1', 'playing < 0 ? 0 : playing'),
    ('playing < 0 ? 0 : playing + 1', 'playing + 1 + (playing < 0)'),
    ('if (seconds[row] <= 0)\n      left.seconds = -1;', 'if (seconds[row] < 0)\n      left.seconds = -1;'),
    ('else if (left.seconds >= 0)', 'else'),
    ('if (row < 0 || row >= count)\n    return {};', 'if (row < 0)\n    return {};'),
    ('playing >= 0 && row', 'row'),
    ('row != playing && row != playing + 1', 'row != playing'),
    ('row != playing && row != playing + 1', 'row != playing + 1'),
    ('.up = row > 0', '.up = true'),
    ('.down = row + 1 < count', '.down = row < count'),
    ('.remove = row != playing', '.remove = true'),
    ('if (playing < 0)\n    return swaps;', ''),
    ('for (; row < playing; ++row)', 'for (; row < playing - 1; ++row)'),
    ('for (; row > playing + 1; --row)', 'for (; row > playing; --row)'),
    ('{top, top + page, top - page}', '{top, top - page, top + page}'),
    ('std::max(0, from)', 'from'),
    ('std::min(count, from + page)', 'from + page'),
    ('rows.size() < EACH && !known(row))', '!known(row))'),
    ('rows.size() < EACH && !known(row))', 'rows.size() < EACH)'),
    ('if (!rows.empty())\n    return rows;\n', ''),
    ('int row = playing + 1; row < count &&', 'int row = 0; row < count &&'),
    (' && row <= playing + LONGEST', ''),
    ('!known(row) && !timed(row)', '!known(row)'),
    ('if (told.empty())\n      continue;', ''),
    ('if (!text.empty())\n      text +=', 'if (true)\n      text +='),
    ('if (!heading.empty())', 'if (true)')))

run((HEAD, CODE), CHANGES, Path(__file__).with_name('music_queue_test.cpp'))
