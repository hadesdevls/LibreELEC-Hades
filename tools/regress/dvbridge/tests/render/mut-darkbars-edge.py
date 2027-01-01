# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage darkbars): what is drawn over the measured bars is looked for in the bars of the place alone (dvbridge_render.c)
PAIRS = [('        if (!dvbridge_sent_area(r->pending, margins))', '        if (!dvbridge_active_area(r->pending, margins))')]
