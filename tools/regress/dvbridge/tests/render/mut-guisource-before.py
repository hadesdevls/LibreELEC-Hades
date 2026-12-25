# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_source.c for p5gui_test.c, mode foldsource (rg_edit): the GUI read in place is not
# taken to be there, so that nothing of it is measured over the bars.
PAIRS = [
    ('    return p && p->inplace ? p->inplace_gui : 0;\n', '    return 0;\n'),
]
