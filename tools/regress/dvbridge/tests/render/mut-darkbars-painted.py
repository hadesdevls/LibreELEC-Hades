
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage darkbars): everything in the bars is painted black, not only what is black in the film
PAIRS = [('    "max(max(color.r, color.g), color.b) <= " DARK_LEVEL ";\\n"\n', '    "true;\\n"\n')]
