# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage sdrshadows) of tools/dvbridge/dvbridge_placebo.c: a scene that says no average mapped by the curve too.
# sdrshadows_test must fail its check of it.
PAIRS = [
    ('source->hdr.max_pq_y > 0.0f && source->hdr.avg_pq_y > 0.0f ? &shadows_function',
     'source->hdr.max_pq_y > 0.0f ? &shadows_function'),
]
