
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage darkbars): a picture lit across the bars does not take them back (dvbridge_darkbars.h)
PAIRS = [('        if (across[0] + DVBRIDGE_DARKBARS_EDGE < pair->bars[0] ||', '        if (false && across[0] + DVBRIDGE_DARKBARS_EDGE < pair->bars[0] ||'),
         ('across[1] + DVBRIDGE_DARKBARS_EDGE < pair->bars[1]) {', 'false) {')]
