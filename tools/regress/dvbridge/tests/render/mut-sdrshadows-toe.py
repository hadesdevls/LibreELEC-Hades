# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage sdrshadows) of tools/dvbridge/dvbridge_placebo.c: the shadows left to the spline.
# sdrshadows_ref.py must fail the tables of dark and middling scenes.
PAIRS = [
    ('const float toe = held * (1.0f - t * t * (3.0f - 2.0f * t));',
     'const float toe = 0.0f * held * t;'),
]
