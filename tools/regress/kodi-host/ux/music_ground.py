#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""music_ground.py <Kodi source>: the pictures behind the music (music/HadesMusicGround.*): which there are, and when each is seen.

Each of the changes listed below must make the same checks fail."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from with_changes import run  # noqa: E402

HEAD, CODE = 'music/HadesMusicGround.h', 'music/HadesMusicGround.cpp'
CHANGES = tuple((CODE, old, new) for old, new in (
    ('  name.remove_prefix(who.size());\n  number();', '  name.remove_prefix(who.size());'),
    ('  name.remove_prefix(KIND.size());\n  number();', '  name.remove_prefix(KIND.size());'),
    ('return name.empty();', 'return true;'),
    ('if (!name.starts_with(who))\n    return false;', ''),
    ('if (!name.starts_with(KIND))\n    return false;', ''),
    ('!picture.empty() && ', ''),
    (' && std::ranges::find(pictures, picture) == pictures.end()', ''),
    ('{"artist", "albumartist"}', '{"albumartist", "artist"}'),
    ('{"artist", "albumartist"}', '{"artist"}'),
    ('    if (!pictures.empty())\n      break;\n', ''),
    ('    std::erase(pictures, first);\n', ''),
    ('pictures.insert(pictures.begin(), first);', 'pictures.push_back(first);'),
    ('if (!first.empty())', 'if (true)'),
    ('    m_due = true;\n    m_since = now;', '    m_due = true;'),
    ('if (!m_due || now - m_since >= WAIT)', 'if (true)'),
    ('if (!m_due || now - m_since >= WAIT)', 'if (!m_due)'),
    ('if (!m_due || now - m_since >= WAIT)', 'if (now - m_since >= WAIT)'),
    ('m_due || (!still', '(!still'),
    ('(!still && now', '(now'),
    ('now - m_since >= EACH', 'now - m_since >= 2 * EACH'),
    ('now - m_since >= EACH', '2 * (now - m_since) >= EACH'),
    ('seen + 1 == pictures.end() ? pictures.front() : *(seen + 1)', 'pictures.back()'),
    (': *(seen + 1);\n    m_since = now;', ': *(seen + 1);'),
    ('    m_picture = pictures.front();\n    m_since = now;', '    m_picture = pictures.front();'),
    ('  m_due = false;\n', '')))
CHANGES += ((HEAD, '{ m_since = now; }', '{ (void)now; }'),)

run((HEAD, CODE), CHANGES, Path(__file__).with_name('music_ground_test.cpp'))
