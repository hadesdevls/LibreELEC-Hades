# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_render.c for atonce_test.c (rg_edit): of a picture mapped first, the whole of it drawn in
# the place of a part.
PAIRS = [
    ('    middle.crop = image->crop;\n',
     ''),
]
