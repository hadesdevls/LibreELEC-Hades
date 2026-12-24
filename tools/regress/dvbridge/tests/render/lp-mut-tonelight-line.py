# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of libplacebo (rg_libplacebo edit file) for tonelight_test.c: each cell of the table in light a line between its ends,
# its middle left out
FILE = 'src/shaders/colorspace.c'
PAIRS = [('        out[1] = 4 * y[2 * i + 1] - 3 * y[2 * i] - y[2 * i + 2];\n', '        out[1] = y[2 * i + 2] - y[2 * i];\n'),
         ('        out[2] = 2 * (y[2 * i] + y[2 * i + 2]) - 4 * y[2 * i + 1];\n', '        out[2] = 0;\n')]

