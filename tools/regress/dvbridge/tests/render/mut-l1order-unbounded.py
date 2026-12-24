# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage l1order) of tools/dvbridge/dvbridge_render.c: the scene of metadata that Hades made taken past the
# source display, as before 2.1. l1order_test must fail its cases of a maximum up to twice the mastering display's.
PAIRS = [
    ('        dvbridge_level1_bound(metadata, bytes, level1);\n', '        (void)0;\n'),
]
