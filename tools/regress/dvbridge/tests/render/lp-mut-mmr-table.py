# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of libplacebo (rg_libplacebo edit file) for the MMR table of the composer (libplacebo-9977, src/dovi_ccm.c):
# the sum of the terms of the Cb axis one step of v too high (2^27) in every entry. With the table on, the
# composed chroma must change; with it off (the default), nothing.
FILE = 'src/dovi_ccm.c'
PAIRS = [
    ('                    if (ints) {\n', '                    sum += a == 1 ? 1 << 27 : 0;\n                    if (ints) {\n'),
]
