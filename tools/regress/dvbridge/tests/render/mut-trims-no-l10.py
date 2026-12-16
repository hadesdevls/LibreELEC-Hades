# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage trims): the target of a level 10 block is not read (the published presets only; l8_target())
PAIRS = [('            return t->l10.target_max_pq;\n',
          '            break;\n')]
