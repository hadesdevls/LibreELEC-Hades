# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage trims): a colour that the chroma weight takes over the peak clipped a channel at a time
PAIRS = [('        f[r] /= hi;\n',
          '        f[r] = f[r] > 1.0 ? 1.0 : f[r];\n')]
