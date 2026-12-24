# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage trims): a colour that the chroma weight takes out of the gamut clipped a channel at a time
PAIRS = [('    const double back = lo < 0 ? grey / (grey - lo) : 1.0;\n',
          '    const double back = 1.0;\n')]
