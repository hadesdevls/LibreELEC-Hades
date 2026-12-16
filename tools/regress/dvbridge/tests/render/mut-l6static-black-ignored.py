# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage l6static): the light levels of a level 6 block that gives a black level alone taken too
PAIRS = [('    if (l6 && l6->l6.max_luminance == 0 && l6->l6.min_luminance == 0)\n',
          '    if (l6 && l6->l6.max_luminance == 0)\n')]
