# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of xbmc/windowing/gbm/PictureByHand.h for by_hand_test.cpp (rg_edit): the number of a curve that nobody saved may be the one of a saved one.
PAIRS = [
    ('std::none_of(saved.begin(), saved.end(), [id](const Curve& one) { return one.id == id; })', 'std::none_of(saved.begin(), saved.end(), [id](const Curve& one) { return one.id == -id; })'),
]
