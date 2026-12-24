# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# An edit of tools/dvbridge/dvbridge_source.c for passes_test.c (rg_edit): a GPU where the packing that makes its own
# luma raises an error as it draws (an enum that OpenGL ES does not know, after the draw). The same frame must be drawn
# again with the luma in a pass of its own: the same bytes, more passes.
PAIRS = [
    ("    glUniform3ui(u->bright, p->bright[0], p->bright[1], p->bright[2]);\n    glDrawArrays(GL_TRIANGLES, 0, 3);\n"
     "    const bool ok = glGetError() == GL_NO_ERROR;\n    if (!ok) {\n",
     "    glUniform3ui(u->bright, p->bright[0], p->bright[1], p->bright[2]);\n    glDrawArrays(GL_TRIANGLES, 0, 3);\n"
     "    glEnable(0xFFFF);\n    const bool ok = glGetError() == GL_NO_ERROR;\n    if (!ok) {\n"),
]
