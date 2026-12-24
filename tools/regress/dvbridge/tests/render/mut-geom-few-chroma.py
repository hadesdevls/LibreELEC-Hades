# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_source.c for geom_bench (rg_edit): in a picture made larger, the second row of chroma
# of a texel reads its rows where the first one does.
PAIRS = [('                const int from = first - 2 * out[0];\n',
          '                const int from = o & 1 ? (t[i][(size_t)(o - 1) * DVBRIDGE_SOURCE_ENTRY] & 1) : first - 2 * out[0];\n')]

