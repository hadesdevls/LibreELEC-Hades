# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage trims): the GLSL keeps the chroma weight in the saturation gain of SDR
PAIRS = [(r'"    float w9 = ipt ? 1.0 : 1.0 + dvbridge_trim_b.x;\n"',
          r'"    float w9 = 1.0 + dvbridge_trim_b.x;\n"')]
