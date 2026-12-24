# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of libplacebo (rg_libplacebo edit file) for passes_test.c: the composed luma never made in the shader that
# reads it (src/renderer.c of the patched source): a pass more in every way that maps the picture, the same bytes.
FILE = 'src/renderer.c'
PAIRS = [
    ('    if (!params->dovi_ccm_luma_in_reader || params->dovi_ccm_only || x->bt1886 ||\n', '    if (true ||\n'),
]
