# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of xbmc/windowing/gbm/PictureByHand.h for by_hand_test.cpp (rg_edit): the curves that nothing names any longer are never forgotten.
PAIRS = [
    ('std::erase_if(m_curves, [&named](const auto& one) { return !named(one.first); });', ''),
]
