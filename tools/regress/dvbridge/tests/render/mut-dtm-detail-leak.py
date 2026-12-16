# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_render.c for dtm_test.c (rg_edit): highlight detail (contrast recovery 0.15) where
# the viewer asked for none. The lowest choice then draws what the mapping draws without it.
PAIRS = [
    ('    if (m->highlight_detail > 0.0f && m->highlight_detail <= DVBRIDGE_HDR10_DETAIL_MAX)\n'
     '        params->contrast_recovery = m->highlight_detail;\n',
     '    params->contrast_recovery = m->highlight_detail > 0.0f ? m->highlight_detail : 0.15f;\n'),
]
