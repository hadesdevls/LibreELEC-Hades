# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage l1order) of tools/dvbridge/dvbridge_placebo.c: the scene of a level 1 that contradicts itself left in
# the colour space, as before 3.0. l1order_test must fail it for every output.
PAIRS = [
    ('        candidate.color.hdr.max_pq_y = candidate.color.hdr.avg_pq_y = 0.0f;\n', '        ;\n'),
]
