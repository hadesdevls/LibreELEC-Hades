# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage dvdefaults): the curve of Dolby Vision mapped to SDR taken for HDR10, HDR10+ and HLG too
PAIRS = [
    ('    if (!dolby_vision)\n        return m->curve;\n',
     ''),
]
