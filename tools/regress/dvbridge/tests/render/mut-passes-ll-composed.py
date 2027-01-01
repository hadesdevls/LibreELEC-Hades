# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_render.c for passes_test.c (rg_edit): Low-Latency never drawn directly, as before
# 3.0: its three ways must fail, and no other.
PAIRS = [
    ("        return r->fragment_quad && !r->ll_rgb && !g.x && !g.y && g.width == 3840 && g.height == 2160;\n",
     "        return false;\n"),
]
