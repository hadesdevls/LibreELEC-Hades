# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of xbmc/windowing/gbm/PictureByHand.h for by_hand_test.cpp (rg_edit): the same curve drawn again takes another number.
PAIRS = [
    ('if (one.fixed == curve.fixed && one.peak == curve.peak && one.points == curve.points && one.name == curve.name)', 'if (false)'),
]
