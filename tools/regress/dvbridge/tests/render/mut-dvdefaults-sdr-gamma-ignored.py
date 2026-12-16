# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage dvdefaults): the automatic curve of Dolby Vision mapped to SDR: every gamma taken as 2.4
PAIRS = [
    ('    const int k = !(x >= 1.0f) ? 0 : x >= 5.0f ? 5 : (int)x;\n',
     '    const int k = 3; /* every gamma taken as 2.4 */\n    (void)x;\n'),
]
