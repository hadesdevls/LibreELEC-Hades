# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_render.c for atonce_test.c (rg_edit): a picture kept as the pixels of the window
# with its first row first, as one of values.
PAIRS = [
    ('at_once ? r->tunnel_flip : formed && r->form_flip',
     'at_once ? r->tunnel_flip : direct && r->form_flip'),
]

