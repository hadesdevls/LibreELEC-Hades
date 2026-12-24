# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of libplacebo (rg_libplacebo edit file) for tonelight_test.c: a picture that nothing maps taken to light and back, as
# before libplacebo-9992
FILE = 'src/shaders/colorspace.c'
PAIRS = [('    if (!need_tone_map && !need_gamut_map && !args->prelinearized &&\n', '    if (!need_tone_map && !need_gamut_map && args->prelinearized &&\n')]
