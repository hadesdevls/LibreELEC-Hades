# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage greyramp): the dither of the copy into 8 bits with another threshold for blue than for red and green:
# a grey comes out with its blue a level apart where the two thresholds round it apart
PAIRS = [('        c = (floor(c * levels + threshold) + 0.00390625) / levels;\\n',
          '        c = (floor(c * levels + vec3(threshold, threshold, 1.0 - threshold)) + 0.00390625) / levels;\\n')]
