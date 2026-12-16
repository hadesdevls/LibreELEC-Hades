# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_render.c for dtm_test.c (rg_edit): a third of a stop of gain where the viewer
# asked for none (the brightness "As mastered"). What the HDR10 display can show well under the knee is no longer drawn
# as it is.
PAIRS = [
    ('    static const float gains[] = {1.0f, 1.0f, 1.2599210f, 1.5874011f, 2.0f};',
     '    static const float gains[] = {1.2599210f, 1.2599210f, 1.2599210f, 1.5874011f, 2.0f};'),
    ('    } else if (m->brightness > DVBRIDGE_HDR10_BRIGHTNESS_HIGHLIGHTS && m->brightness <= DVBRIDGE_HDR10_BRIGHTNESS_STOP) {',
     '    } else if (m->brightness >= 0 && m->brightness <= DVBRIDGE_HDR10_BRIGHTNESS_STOP) {'),
]
