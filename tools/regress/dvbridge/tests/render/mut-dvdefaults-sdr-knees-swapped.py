# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage dvdefaults): the automatic curve of Dolby Vision mapped to SDR with the two knees the other way round
PAIRS = [
    ('    return white >= knee_whites[k][0] && white <= knee_whites[k][1] ? DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO\n                                                                    : DVBRIDGE_HDR10_CURVE_BT2390;\n',
     '    return white >= knee_whites[k][0] && white <= knee_whites[k][1] ? DVBRIDGE_HDR10_CURVE_BT2390\n                                                                    : DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO;\n'),
]
