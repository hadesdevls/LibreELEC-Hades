# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage trims): of two level 2 blocks for the display's target, the last in the order of the metadata
PAIRS = [('        if (best < 0 || distance < best_distance) {\n',
          '        if (best < 0 || distance < best_distance ||\n'
          '            (distance == best_distance && target == av_dovi_get_ext(m, best)->l2.target_max_pq)) {\n')]
