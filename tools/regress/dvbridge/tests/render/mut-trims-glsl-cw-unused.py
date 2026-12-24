# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage trims): the GLSL leaves out the chroma weight of SDR
PAIRS = [(r'"    if (ipt && dvbridge_trim_b.x != 0.0) {\n"',
          r'"    if (false) {\n"')]
