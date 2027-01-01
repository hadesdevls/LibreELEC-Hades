# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage blacklift) of each of the three shaders that lift the black (dvbridge_source.c, the direct way of
# dvbridge_render.c, pack_gles300.frag): the straight line (DVBRIDGE_BLACK_LIFT_EVEN, videoscreen.hadesdvblackliftcurve)
# not read, so that every lift falls with the square of the distance. blacklift_check.py must fail it in each transport.
PAIRS = [('_lift > 0xFFFFu ?', '_lift > 0xFFFFFFFEu ?')]
