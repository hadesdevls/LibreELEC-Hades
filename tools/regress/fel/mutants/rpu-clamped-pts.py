# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Treat a duplicated time zero as a unique carrier.
FILE = 'tools/dvbridge/dvbridge_fel.c'
PAIRS = [
    ('same_time(carrier, f->zero, f->tolerance))',
     'false && same_time(carrier, f->zero, f->tolerance))'),
]
