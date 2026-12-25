# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_render.c for p5gui_test.c, mode sent (rg_edit): the lift of the black that the packer
# makes after the planes is not told to who reads them.
PAIRS = [
    ('        sent->black_lift = r->black_lift;\n', ''),
]
