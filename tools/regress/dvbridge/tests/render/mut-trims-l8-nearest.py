# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage trims): of the level 8 blocks for the display, the nearest to its peak, not the first
PAIRS = [('        if (distance > 1 || best8 >= 0)\n            continue;\n',
          '        if (distance > 1 || (best8 >= 0 && distance >= (best8_target > want ? best8_target - want\n'
          '                                                                             : want - best8_target)))\n'
          '            continue;\n')]
