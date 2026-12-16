# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage trims): the reference applies slope, offset and power in linear light over the target's peak (SMPTE
# ST 2094-10 Annex B.3 (8), the way the pass drew them before)
PAIRS = [('        const double q = dvbridge_trim_nits_to_pq(in[i] * y3);\n',
          '        const double q = in[i] > 0 ? in[i] : 0;\n'),
         ('        f[i] = dvbridge_trim_pq_to_nits(lo + w * pow(v, (double)t->power)) / y3;\n',
          '        f[i] = lo + w * pow(v, (double)t->power);\n')]
