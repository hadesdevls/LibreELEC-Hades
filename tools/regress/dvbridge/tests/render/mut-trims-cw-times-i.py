# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage trims): the chroma weight of SDR as a share of the intensity, not added to it
PAIRS = [('    double i1 = i + cw * sqrt(p * p + q * q), m = 1.0, lo = 0.0;\n',
          '    double i1 = i * (1 + 4 * cw * sqrt(p * p + q * q)), m = 1.0, lo = 0.0;\n')]
