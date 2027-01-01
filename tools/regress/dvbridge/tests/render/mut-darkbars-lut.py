
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage darkbars): the bars are not written again after a 3D LUT
PAIRS = [('#define DARK_BAR_AGAIN(alpha) "if(color.a > 2.5) color', '#define DARK_BAR_AGAIN(alpha) "if(color.a > 9.5) color')]
