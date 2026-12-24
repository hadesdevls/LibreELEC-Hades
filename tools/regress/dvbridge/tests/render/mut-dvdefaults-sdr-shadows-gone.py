# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage dvdefaults): the automatic curve of Dolby Vision mapped to SDR: BT.2390 at 100 cd/m2 and gamma 2.4 too, as before 3.0
PAIRS = [
    ('    if (k == 3 && white > 99.5f && white < 100.5f)\n',
     '    if (k == 9)\n'),
]
