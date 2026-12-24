# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# An edit of a copy of src/fidbench.c (rg_edit): FB_MMRT=1 asks the bridge for the table of the MMR terms
# (dvbridge_render_use_mmr_table()) in floats and FB_MMRT=2 in integers (dvbridge_render_use_mmr_integers()); FB_ROWS=1
# asks for the rows of 4:2:2 by the compute pass (dvbridge_render_use_compute_rows()) and FB_ROWS=2 for them by the
# fragment pass all the same (dvbridge_render_use_fragment_rows()). Each direct way says which pass made its rows.
PAIRS = [
    ('  dvbridge_render_set_step(g.renderer, envi("FB_STEP", 0));\n',
     '  dvbridge_render_set_step(g.renderer, envi("FB_STEP", 0));\n'
     '  if (envi("FB_MMRT", 0))\n'
     '    dvbridge_render_use_mmr_table(g.renderer, true);\n'
     '  dvbridge_render_use_mmr_integers(g.renderer, envi("FB_MMRT", 0) == 2);\n'
     '  dvbridge_render_use_compute_rows(g.renderer, envi("FB_ROWS", 0) != 0);\n'
     '  dvbridge_render_use_fragment_rows(g.renderer, envi("FB_ROWS", 0) == 2);\n'
     '  printf("MMR table: %s\\n", dvbridge_render_mmr_table(g.renderer) ? "on" : "off");\n'),
    ('    if (direct)\n      WriteFile(dir, tag, number, "direct.rgba", g->bytes, (size_t)W * H * 4);\n',
     '    if (direct)\n      WriteFile(dir, tag, number, "direct.rgba", g->bytes, (size_t)W * H * 4);\n'
     '    printf("picture %u: rows computed %d\\n", number, dvbridge_render_rows_computed(g->renderer));\n'),
]
