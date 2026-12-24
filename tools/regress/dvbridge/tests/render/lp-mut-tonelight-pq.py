# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of libplacebo (rg_libplacebo edit file) for tonelight_test.c: the tone curve never read from its table in light, but in PQ
# from 256 values, as before libplacebo-9991
FILE = 'src/shaders/colorspace.c'
PAIRS = [('obj && obj->pq_state > 0)\n        curve = tone_light(', 'obj && obj->pq_state > 1000)\n        curve = tone_light(')]

