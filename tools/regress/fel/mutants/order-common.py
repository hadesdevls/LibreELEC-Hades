# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# A mutant of the enhancement layer's module (late_at(), keys_match()): where the layer comes late, two random-access pictures of one packet and one number are taken for the
# same picture.
FILE = 'tools/dvbridge/dvbridge_fel.c'
PAIRS = [
    ('            if (common_key && late_at(f, packet->pts)) {\n',
     '            if (false) {\n'),
]
