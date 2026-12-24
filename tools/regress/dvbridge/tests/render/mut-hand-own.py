# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_placebo.c for hand_test.c (rg_edit): the colours of the display that the user measured are read and not used on
# an SDR display.
PAIRS = [
    ('    m->sdr_own = !all;\n', '    m->sdr_own = false;\n'),
]
