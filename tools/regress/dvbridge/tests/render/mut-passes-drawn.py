# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_render.c for passes_test.c (rg_edit): the luma of native Dolby Vision always
# drawn in a pass of its own, as before 2.1. The same bytes, a pass more in native and in scaled.
PAIRS = [
    ("    if (r->all_rows || r->ipt || r->identity_taken || !dvbridge_source_can_own_luma(r->source_packer))\n",
     "    if (r->ready || true)\n"),
]
