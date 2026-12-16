# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage cliptrim) of tools/dvbridge/dvbridge_placebo.c: the clip worked out and not given to the mapping. cliptrim_test must fail it in the checks of the mapping and its table and no other.
PAIRS = [
    ('        source->hdr.max_pq_y = moved < 1.0f ? moved : 1.0f;\n',
     '        source->hdr.max_pq_y = level1->max;\n'),
]
