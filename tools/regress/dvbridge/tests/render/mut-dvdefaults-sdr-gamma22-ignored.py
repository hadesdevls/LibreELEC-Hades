# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage dvdefaults): the automatic curve of Dolby Vision mapped to SDR: the gamma 2.2 of Bright room (its flag gamma22) taken as 2.4
PAIRS = [
    ('m->gamma > 0.0f ? m->gamma : m->gamma22 ? 2.2f : 2.4f',
     'm->gamma > 0.0f ? m->gamma : 2.4f'),
]
