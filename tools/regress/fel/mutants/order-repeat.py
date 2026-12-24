# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# A mutant of the enhancement layer's module (late_at(), keys_match()): an access unit that repeats a picture is queued like any other.
FILE = 'tools/dvbridge/dvbridge_fel.c'
PAIRS = [
    ('        if (!f->timed && own_sets &&\n'
     '            repeats_picture(f, layer_type, f->enhancement_order.parser->output_picture_number)) {\n',
     '        if (repeats_picture(f, layer_type, f->enhancement_order.parser->output_picture_number) && f->timed) {\n'),
]
