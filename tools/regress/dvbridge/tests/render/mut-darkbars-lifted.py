
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage darkbars): Low-Latency lifts the black of the bars as before (mask_low_latency() of dvbridge_render.c)
PAIRS = [('dark = mask->dark && lift && !pattern;', 'dark = false;')]
