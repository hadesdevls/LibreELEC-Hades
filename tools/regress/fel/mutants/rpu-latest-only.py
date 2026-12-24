# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Forget every carrier but the last one.
FILE = 'tools/dvbridge/dvbridge_fel.c'
PAIRS = [
    ('const unsigned k = f->next_ring++ % RING_MAX;',
     'const unsigned k = 0;'),
]
