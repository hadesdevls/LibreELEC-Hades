# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of libplacebo (rg_libplacebo edit file) for tonelight_test.c: the table in light kept from the first scene to the next
# ones
FILE = 'src/shaders/colorspace.c'
PAIRS = [('        .update     = !pl_tone_map_params_equal(tone, &obj->tone.light_params),\n', '        .update     = false,\n')]

