# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage dvdefaults): the automatic curve of Dolby Vision mapped to SDR: the dimmest and the brightest white of libplacebo's knee given the report's
PAIRS = [
    ('    return white >= knee_whites[k][0] && white <= knee_whites[k][1]',
     '    return white > knee_whites[k][0] && white < knee_whites[k][1]'),
]
