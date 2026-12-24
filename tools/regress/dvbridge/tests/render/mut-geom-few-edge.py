# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_source.c for geom_bench (rg_edit): in the tables of a picture made larger, what a
# position reads beyond the edge of the picture is left out, not taken as the sample at the edge.
PAIRS = [('        w[at - *first] += e[2 + i];\n', '        w[at - *first] += at == e[0] + i ? e[2 + i] : 0;\n')]

