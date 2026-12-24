# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage tunnelpack): a picture packed as it is drawn leaves a picture to draw on, which nothing drew
PAIRS = [('        r->packed = ok && at_once;\n', '        r->packed = false;\n')]
