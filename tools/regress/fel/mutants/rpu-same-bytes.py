# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Deduplicate on coded bytes alone.
FILE = 'tools/dvbridge/dvbridge_fel.c'
PAIRS = [
    ('!memcmp(p->parsed->data, parsed, parsed_size)) {',
     'true) {'),
]
