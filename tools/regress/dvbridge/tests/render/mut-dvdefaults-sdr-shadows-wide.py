# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage dvdefaults): the automatic curve of Dolby Vision mapped to SDR: the spline with the shadows of BT.2390 for every white of gamma 2.4
PAIRS = [
    ('    if (k == 3 && white > 99.5f && white < 100.5f)\n',
     '    if (k == 3)\n'),
]
