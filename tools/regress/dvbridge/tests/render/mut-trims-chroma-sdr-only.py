# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage trims): chroma weight and saturation gain on an SDR output only, not on a Low-Latency one
PAIRS = [('           : low_latency    ? DVBRIDGE_TRIM_COLOR_B3\n',
          '           : low_latency    ? DVBRIDGE_TRIM_COLOR_NONE\n')]
