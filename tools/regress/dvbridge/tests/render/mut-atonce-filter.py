# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_render.c for atonce_test.c (rg_edit): a picture mapped first made larger with another
# filter.
PAIRS = [
    ('    second.sigmoid_params = NULL;\n',
     '    second.sigmoid_params = NULL;\n    second.upscaler = &pl_filter_bilinear;\n'),
]
