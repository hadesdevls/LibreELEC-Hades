# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Mutant of tools/dvbridge/dvbridge_source.c (stage ipt, ipt-mutants): cell 16383 of the OETF table of pass 9 (PQ(0),
# for 0, negative and subnormal values) with a quadratic that is not 0. oetf1() takes t from the bits of any value and
# counts on that cell to make it count for nothing; ipt_tables() checks it and makes no tables, so the pictures go
# without the tunnel, which ipt-bytes sees.
PAIRS = [
    ('        o[4 * 16383 + 1] = (float)(z - (double)o[4 * 16383]);\n',
     '        o[4 * 16383 + 1] = (float)(z - (double)o[4 * 16383]);\n'
     '        o[4 * 16383 + 2] = 1.0f / 64.0f;\n'),
]
