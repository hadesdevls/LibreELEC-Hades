# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_clf.c for hand_test.c (rg_edit): a table that a .clf asks to be read by its cube is read by its tetrahedra.
PAIRS = [
    ('lut->trilinear = !between || is(*between, "trilinear");', 'lut->trilinear = between && is(*between, "trilinear");'),
]
