# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage llcurve): the spline of the setting of Low-Latency, its default, drawn as the curve of SMPTE ST 2094-10
# (the default before 2.0): every value but BT.2390's gives SMPTE ST 2094-10
PAIRS = [('           : value == 3 ? DVBRIDGE_HDR10_CURVE_ST2094_10\n',
          '           : value != 1 ? DVBRIDGE_HDR10_CURVE_ST2094_10\n')]
