# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_render.c for sdrgamut_test.c (rg_edit): an SDR picture drawn as it is goes out in
# BT.709 whatever container the display is told (the rule before 1.3, point 37: SDR of BT.2020 with an upscaler was
# drawn in BT.709 and sent as BT.2020). The test must see that its BT.2020 picture then holds nothing outside BT.709.
PAIRS = [
    ("""        target.color.primaries = plain->sdr_container == DVBRIDGE_PLAIN_PRIM_BT2020 ? PL_COLOR_PRIM_BT_2020
                                                                                    : PL_COLOR_PRIM_BT_709;""",
     """        target.color.primaries = PL_COLOR_PRIM_BT_709;"""),
]
