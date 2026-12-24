# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_source.c for geom_bench (rg_edit): in the table of the luma's rows of a picture made
# larger, the weights laid from the first row of the texel, not from the first row read.
PAIRS = [('few_half(out + 1, (first & 3) + k, w[k]);', 'few_half(out + 1, k, w[k]);')]

