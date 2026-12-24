# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of libplacebo (rg_libplacebo edit file) for plainchroma_test.c: the overshoot told in a tenth of its codes: the
# halo of an edge is below the code that is left, and stays
FILE = 'src/shaders/sampling.c'
PAIRS = [('          SH_FLOAT(cfg->antiring_edges), type, SH_FLOAT(256.0f * scale));',
          '          SH_FLOAT(cfg->antiring_edges), type, SH_FLOAT(25.6f * scale));')]
