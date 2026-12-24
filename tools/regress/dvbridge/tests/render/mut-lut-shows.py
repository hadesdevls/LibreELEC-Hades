# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_lut.c for lut3d_test.c (rg_edit): only white is looked at. A LUT that takes the greys
# to black must then be taken for a good one.
PAIRS = [
    ("white - black >= 0.2f && grey - black >= 0.05f && white - grey > -0.02f", "white - black >= 0.2f"),
]
