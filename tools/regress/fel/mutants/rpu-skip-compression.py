# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Ignore compressed metadata before delivery.
FILE = 'tools/dvbridge/dvbridge_fel.c'
PAIRS = [
    ('(!f->rpu.use_prev && !f->rpu.compressed)',
     '!f->rpu.use_prev'),
]
