# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_colour.c for hand_test.c (rg_edit): a colour that is made stronger is not brought back to what the display
# shows, in the shader alone.
PAIRS = [
    ('    "if (reach > most)\\n"\n', '    "if (false)\\n"\n'),
]
