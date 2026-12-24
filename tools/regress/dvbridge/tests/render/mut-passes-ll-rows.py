# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_render.c for passes_test.c (rg_edit): the last steps of Low-Latency take the row of
# the target for that of the raster, also where the first row of the target is the last of the raster: the test pattern
# upside down, other bytes than the composed way. (Since 3.0 only the pattern asks for the row: without it nothing of
# that is in the shader.)
PAIRS = [
    ("        .prelude = mask->packed && mask->flip\n", "        .prelude = false\n"),
]
