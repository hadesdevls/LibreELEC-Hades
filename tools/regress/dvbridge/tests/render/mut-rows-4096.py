# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# The other reader of the texels of the enhancement layer, for lp-mut-4096.py and lp-rows-float-4096.py (rg_edit of
# tools/dvbridge/dvbridge_source.c): the packing that makes the luma of a native picture itself (PACK_LAYER) takes away
# the 4096 that those edits add to them, as libplacebo's own readers do.
PAIRS = [
    ('int e = int((q.y & 1) == 0 ? r.x : r.y);', 'int e = int((q.y & 1) == 0 ? r.x : r.y) - 4096;'),
]
