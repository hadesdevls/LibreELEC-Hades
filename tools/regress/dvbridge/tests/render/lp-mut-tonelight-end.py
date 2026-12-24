# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of libplacebo (rg_libplacebo edit file) for tonelight_test.c: the last entry of the table in light, which is the peak
# and nothing past it, is not written whole
FILE = 'src/shaders/colorspace.c'
PAIRS = [('        out[1] = out[2] = out[3] = 0;\n', '')]
