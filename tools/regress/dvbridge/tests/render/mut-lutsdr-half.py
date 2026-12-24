# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of system/shaders/GLES/2.0/gles_lut3d.frag for lutsdr_test.c (rg_edit): the LUT on all of the picture where only
# a part is asked for. The half to compare must then not be there, on every way.
PAIRS = [
    (" || gl_FragCoord.x < m_lut3dSignal.w", ""),
]
