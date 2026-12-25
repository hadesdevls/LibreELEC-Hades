# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_source.c for p5gui_test.c, mode foldsource (rg_edit): what the GUI read in place draws
# over the bars taken with the alpha of the picture, which was not made for that frame.
PAIRS = [
    ('        glUniform1i(p->cg_alone, p->inplace);\n', '        glUniform1i(p->cg_alone, 0);\n'),
]
