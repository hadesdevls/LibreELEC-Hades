# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of libplacebo (rg_libplacebo edit file) for tonelight_test.c: the table in light with 14 octaves under the peak, not 40:
# one line below them, where the shadows are
FILE = 'src/shaders/colorspace.c'
PAIRS = [('TONE_OCTAVES = 40,', 'TONE_OCTAVES = 14,')]
