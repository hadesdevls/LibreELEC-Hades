# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# An edit of tools/dvbridge/dvbridge_source.c for passes_test.c (rg_edit): a GPU where the packing that makes its own
# luma raises an error as it draws (an enum that OpenGL ES does not know, after the draw). The same frame must be drawn
# again with the luma in a pass of its own: the same bytes, more passes.
PAIRS = [
    ("    const bool ok = glGetError() == GL_NO_ERROR;\n    if (!ok) {\n        dvbridge_gl_drain_errors();\n"
     "        p->own_failed = true;\n",
     "    glEnable(0xFFFF);\n    const bool ok = glGetError() == GL_NO_ERROR;\n    if (!ok) {\n"
     "        dvbridge_gl_drain_errors();\n        p->own_failed = true;\n"),
]
