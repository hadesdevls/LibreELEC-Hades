# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage dvdefaults): the tone mapping method of the video "BT.2390, libplacebo's knee" no longer deciding first
PAIRS = [
    ('    if (libplacebo_knee)\n        return DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO;\n',
     ''),
]
