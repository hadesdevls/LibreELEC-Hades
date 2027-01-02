# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage plainstep): the planes made smaller without the place of the chroma beside the luma
PAIRS = [('(image->crop.x0 - plane->shift_x) * kx', 'image->crop.x0 * kx'),
         ('(image->crop.x1 - plane->shift_x) * kx', 'image->crop.x1 * kx')]
