# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of libplacebo (rg_libplacebo edit file) for dtm_test.c: the gain of target_gain (libplacebo-9100) taken for
# the curve but not applied after it (src/shaders/colorspace.c of the patched source). A brighter choice draws a darker
# picture than without it.
FILE = 'src/shaders/colorspace.c'
PAIRS = [
    ('        dt_exposure *= gain;\n', '        /* (mutant: the exposure not raised by the gain) */\n'),
]
