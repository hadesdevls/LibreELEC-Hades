# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Mutant of tools/dvbridge/dvbridge_source.c (stage ipt, ipt-mutants): cell 0 of the EOTF table of pass 9 (0, for
# values below 2^-22) with a quadratic that is not 0. eotf1() takes t from the bits of any value and counts on that
# cell to make it count for nothing; ipt_tables() checks it and makes no tables, so the pictures go without the
# tunnel, which ipt-bytes sees.
PAIRS = [
    ('    for (int k = 0; ok && k < 16256; ++k) {\n',
     '    e[1] = 1.0f / 64.0f;\n'
     '    for (int k = 0; ok && k < 16256; ++k) {\n'),
]
