# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage greyramp): the Cb of the transport from a luma 0.1 % above the pixel's: the chroma of a light grey is no
# longer at its middle
PAIRS = [('                   : 2048.0 + 3584.0 * (e.b - ye) / 1.8814;\n',
          '                   : 2048.0 + 3584.0 * (e.b - ye * 1.001) / 1.8814;\n')]
