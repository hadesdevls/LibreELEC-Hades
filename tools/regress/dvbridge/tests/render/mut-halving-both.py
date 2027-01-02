# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of the bridge (dvbridge_render.c) for halving_test.c, with a GPU that refuses the shader that halves a picture
# as it reads it: the luma composed as it is read given up
# with it.
PAIRS = [
    ('        params->halve_in_reader = false;\n        ok = r->halve_failed',
     '        params->halve_in_reader = params->dovi_ccm_luma_in_reader = false;\n        r->luma_apart = true;\n        ok = r->halve_failed'),
]
