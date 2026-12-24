# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Treat a duplicated time zero as a unique carrier.
FILE = 'tools/dvbridge/dvbridge_fel.c'
PAIRS = [
    ('(f->rpu.use_prev || f->rpu.compressed) && no_one_time(f, carrier))',
     '(f->rpu.use_prev || f->rpu.compressed) && false && no_one_time(f, carrier))'),
]
