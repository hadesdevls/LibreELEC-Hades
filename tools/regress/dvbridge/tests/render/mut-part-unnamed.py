# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_gl_part.c for stereo3d_repeat_test.c (rg_edit): a part taken as held whatever the
# picture: a buffer of Kodi's renderer that comes round again with a new picture (three of them) gives the view of the
# picture it held before.
PAIRS = [
    ('    if (part && planes && out && picture && part->picture == picture && part->layout == (int)layout &&',
     '    if (part && planes && out && picture && part->picture && part->layout == (int)layout &&'),
]
