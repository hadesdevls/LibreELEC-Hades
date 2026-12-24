# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage sdrshadows) of tools/dvbridge/dvbridge_placebo.c: libplacebo's knee adaptation for every scene.
# sdrshadows_ref.py must fail tables of dark, middling and bright scenes.
PAIRS = [
    ('    part.constants.knee_adaptation = shadows_way(&SHADOWS_ADAPT, average);\n',
     '    (void)SHADOWS_ADAPT;\n'),
]
