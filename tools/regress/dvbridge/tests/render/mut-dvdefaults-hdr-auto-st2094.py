# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage dvdefaults): the automatic curve of Dolby Vision mapped to an HDR display back to SMPTE ST 2094-10, the default before 2.0
PAIRS = [
    ('               ? (dolby_vision ? DVBRIDGE_HDR10_CURVE_SPLINE : DVBRIDGE_HDR10_CURVE_BT2390)\n',
     '               ? (dolby_vision ? DVBRIDGE_HDR10_CURVE_ST2094_10 : DVBRIDGE_HDR10_CURVE_BT2390)\n'),
]
