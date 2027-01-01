# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage trims): the GLSL acts over the whole of PQ whatever the level (the range of level 8 left out)
PAIRS = [(r'"        float lo = dvbridge_trim_c.x, w = dvbridge_trim_c.y - dvbridge_trim_c.x;\n"',
          r'"        float lo = 0.0, w = 1.0;\n"')]
