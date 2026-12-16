# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage trims): a level 3 minimum below 0 refuses the whole block (the rule until 2.0)
PAIRS = [('    mn = mn < 0.0 ? 0.0 : mn;\n', ''),
         ('    if (!(mn < av && av < mx && mx <= 1))\n', '    if (!(0 <= mn && mn < av && av < mx && mx <= 1))\n')]
