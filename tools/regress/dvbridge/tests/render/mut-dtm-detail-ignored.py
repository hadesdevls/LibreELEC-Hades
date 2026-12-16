# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_render.c for dtm_test.c (rg_edit): the highlight detail asked for not applied. No
# choice of it changes the picture.
PAIRS = [
    ('        params->contrast_recovery = m->highlight_detail;\n', '        (void)params;\n'),
]
