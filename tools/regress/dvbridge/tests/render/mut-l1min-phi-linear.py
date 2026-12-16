# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage l1min) of tools/dvbridge/dvbridge_placebo.c: the input read at x - S (1 - t) instead of x - S (1 - t)^2
# between the minimum and the average. l1min_ref.py must fail it in the tables with a response, and l1min_test pass.
PAIRS = [
    ('            x = fmaxf(x - s * u * u, lo);\n',
     '            x = fmaxf(x - s * u, lo);\n'),
]
