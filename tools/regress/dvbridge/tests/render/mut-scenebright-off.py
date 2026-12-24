# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage scenebright) of tools/dvbridge/dvbridge_placebo.c: libplacebo's own strength for every scene, as before
# 2.1. scenebright_test must fail its checks of the averages.
PAIRS = [
    ('        params->tone_constants.knee_adaptation = scene_adaptation(source->hdr.avg_pq_y);\n',
     '        (void)scene_adaptation(source->hdr.avg_pq_y);\n'),
]
