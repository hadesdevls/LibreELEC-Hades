# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage trims): the GLSL applies chroma weight and saturation gain to an HDR10 output as well
PAIRS = [(r'"    if (dvbridge_trim_b.w > 0.0 && (!pq || dvbridge_trim_b.y != 0.0) && y > 0.0)\n"',
          r'"    if (y > 0.0)\n"')]
