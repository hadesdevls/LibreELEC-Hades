# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_render.c for lut3d_test.c (rg_edit): what a picture was drawn from does not say
# whether half of it goes without the LUT. A picture that has a name, asked for again to compare, is then the one before.
PAIRS = [
    ("    k->lut_half = !dvbridge_lut_chain_empty(&r->lut) && r->lut_half;\n", ""),
]
