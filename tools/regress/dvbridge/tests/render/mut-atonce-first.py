# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_render.c for atonce_test.c (rg_edit): a picture made larger mapped before that without the
# step-down too.
PAIRS = [
    ('r->enlarges && r->step >= 1)',
     'r->enlarges && r->step >= 0)'),
]
