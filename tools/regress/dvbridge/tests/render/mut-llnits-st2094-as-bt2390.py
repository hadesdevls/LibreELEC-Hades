# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage llnits): the curve of SMPTE ST 2094-10 drawn as BT.2390
PAIRS = [('        : m->curve == DVBRIDGE_HDR10_CURVE_ST2094_10 ? &pl_tone_map_st2094_10\n',
          '        : m->curve == DVBRIDGE_HDR10_CURVE_ST2094_10 ? &pl_tone_map_bt2390\n')]
