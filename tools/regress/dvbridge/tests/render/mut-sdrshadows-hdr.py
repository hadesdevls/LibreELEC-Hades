# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage sdrshadows) of tools/dvbridge/dvbridge_placebo.c: the curve taken for an HDR display too.
# sdrshadows_test must fail its check of it.
PAIRS = [
    ('!(m->curve == DVBRIDGE_HDR10_CURVE_SPLINE_SHADOWS && m->target == DVBRIDGE_HDR10_TARGET_SDR))',
     'm->curve != DVBRIDGE_HDR10_CURVE_SPLINE_SHADOWS)'),
]
