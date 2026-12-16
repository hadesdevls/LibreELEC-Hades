# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage trims): a level 2 block is taken in metadata of content mapping v4.0
PAIRS = [('        if (distance > 1 || cm40)\n',
          '        if (distance > 1)\n')]
