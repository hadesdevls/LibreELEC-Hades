# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of xbmc/windowing/gbm/PictureByHand.h for by_hand_test.cpp (rg_edit): the lights of a curve are written without decimals.
PAIRS = [
    ('v < 1.0f ? 4 : v < 100.0f ? 3 : v < 1000.0f ? 2 : 1', '0'),
]
