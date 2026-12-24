# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Match coded units from unrelated packets.
FILE = 'tools/dvbridge/dvbridge_fel.c'
PAIRS = [
    ('if (f->ring[k].carrier != carrier)',
     'if (false && f->ring[k].carrier != carrier)'),
]
