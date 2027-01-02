# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage plainstep): the planes made smaller by taking one sample of each few
PAIRS = [('from.y1 - from.y0 > height + 1e-3f ? down : place', 'from.y1 - from.y0 > height + 1e-3f ? &pl_filter_nearest : place'),
         ('from.x1 - from.x0 > width + 1e-3f ? down : place', 'from.x1 - from.x0 > width + 1e-3f ? &pl_filter_nearest : place')]
