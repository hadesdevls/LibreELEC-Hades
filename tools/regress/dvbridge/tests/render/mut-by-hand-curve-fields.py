# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of xbmc/windowing/gbm/PictureByHand.h for by_hand_test.cpp (rg_edit): the text of a curve may have more in it than a curve has.
PAIRS = [
    ('if (fields.size() != 4 || (', 'if (fields.size() < 4 || ('),
]
