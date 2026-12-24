# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Ignore references to a previous mapping when choosing the final metadata.
FILE = 'tools/dvbridge/dvbridge_fel.c'
PAIRS = [
    ('(!f->rpu.use_prev && !f->rpu.compressed)',
     '!f->rpu.compressed'),
]
