
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage darkbars): a picture drawn again keeps the bars that it was drawn with
PAIRS = [('        memcpy(k->dark_bars, r->dark_bars, sizeof(k->dark_bars));\n', '        (void)0;\n')]
