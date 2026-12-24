# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# An edit of tools/dvbridge/dvbridge_source.c for passes_test.c (rg_edit): a GPU whose compiler refuses one of the
# programs that make their own luma. None of them is used: the luma in a pass of its own, the same bytes.
PAIRS = [
    ('static const char PACK_ROWS[] = PACK_OWN(\n', 'static const char PACK_ROWS[] = PACK_OWN(\n    "not GLSL\\n"\n'),
]
