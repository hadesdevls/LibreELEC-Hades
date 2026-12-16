# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage trims): chroma weight and saturation gain on an SDR output only, not on a Low-Latency one
PAIRS = [('    v->b[3] = sdr_power > 0.0f || low_latency ? 1.0f : 0.0f;\n',
          '    v->b[3] = sdr_power > 0.0f ? 1.0f : 0.0f;\n')]
