# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage sdrshadows) of tools/dvbridge/dvbridge_placebo.c: a bright scene left whole to the spline.
# sdrshadows_ref.py must fail the tables of bright scenes, and no other.
PAIRS = [
    ('(toe + (1.0f - toe) * whole)',
     '(toe + (1.0f - toe) * 0.0f * whole)'),
]
