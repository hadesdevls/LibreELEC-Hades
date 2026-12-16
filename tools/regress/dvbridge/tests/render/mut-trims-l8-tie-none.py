# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage trims): two level 8 blocks for the display give no pass (the rule until 2.0)
PAIRS = [('        if (distance > 1 || best8 >= 0)\n            continue;\n        best8 = i;\n',
          '        if (distance > 1 || best8 == -2)\n            continue;\n        if (best8 >= 0) {\n'
          '            best8 = -2;\n            continue;\n        }\n        best8 = i;\n')]
