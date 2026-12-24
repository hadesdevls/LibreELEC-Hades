# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# The other reader of the rows of the enhancement layer, for lp-mut-4096.py and lp-rows-float-4096.py (rg_edit of
# tools/dvbridge/dvbridge_source.c): the packing that makes the luma of a native picture itself (PACK_LAYER) takes away
# the 4096 that those edits add in libplacebo's vertical pass, as they do in its horizontal pass.
PAIRS = [
    ('int(texelFetch(layer_plane, ivec2(clamp(n, 0, layer_last), y), 0).r) & 0xFFFF;',
     'int(texelFetch(layer_plane, ivec2(clamp(n, 0, layer_last), y), 0).r) - 4096;'),
]
