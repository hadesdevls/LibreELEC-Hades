# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage l6static): the light levels of a level 6 block of light levels alone left out (the rule until 2.0)
PAIRS = [('    if (l6 && l6->l6.max_luminance == 0 && l6->l6.min_luminance == 0)\n        level6_light(out, l6);\n',
          '')]
