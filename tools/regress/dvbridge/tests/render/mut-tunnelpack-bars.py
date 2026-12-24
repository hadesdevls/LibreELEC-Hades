# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage tunnelpack): the bars of a picture packed as it is drawn are the zeros of RGB, not black as it is packed
PAIRS = [('(float[4]){128.0f / 255.0f, 16.0f / 255.0f, 0.0f, 1.0f}', '(float[4]){0.0f, 0.0f, 0.0f, 1.0f}')]
