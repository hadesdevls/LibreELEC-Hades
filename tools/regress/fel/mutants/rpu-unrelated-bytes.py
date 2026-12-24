# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Trust the carrier even when the coded RPU does not match.
FILE = 'tools/dvbridge/dvbridge_fel.c'
PAIRS = [
    ('return ring_coded(r, rpu->data, rpu->size) ? r->parsed : NULL;',
     'return r->parsed;'),
]
