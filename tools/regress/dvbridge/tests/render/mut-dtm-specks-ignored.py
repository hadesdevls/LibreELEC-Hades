# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_measured.c for dtm_test.c (rg_edit): the share of the brightest places to leave
# out (params.leave_out) never applied. The brightest of a picture with the specks left out is its brightest place.
PAIRS = [
    ('    if (m->p.leave_out > 0.0f) {\n        memset(m->places', '    if (m->p.leave_out > 1.0f) {\n        memset(m->places'),
]
