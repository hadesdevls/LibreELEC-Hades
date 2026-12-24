# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage tunnelpack): a picture at an odd column is packed as it is drawn, its pairs without their even pixel
PAIRS = [('           view.dst_height > 0 && !(view.dst_x & 1) && !(view.dst_width & 1) &&\n', '           view.dst_height > 0 &&\n')]
