# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of libplacebo (rg_libplacebo edit file) for plainchroma_test.c: the clamp not told apart (as the
# anti-ringing of libplacebo itself): the crests of a fine pattern are cut as well
FILE = 'src/shaders/sampling.c'
PAIRS = [('    return clamp(one - keep, zero, one) * ', '    return clamp(one - 0.0 * keep, zero, one) * ')]
