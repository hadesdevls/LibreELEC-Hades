# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Keep readings when the time origin moves.
FILE = 'tools/dvbridge/dvbridge_fel.c'
PAIRS = [
    ('    /* Both carriers and pending RPUs belong to the previous timeline. */\n    forget_ring(f);',
     '    /* Keep the old carrier times. */'),
]
