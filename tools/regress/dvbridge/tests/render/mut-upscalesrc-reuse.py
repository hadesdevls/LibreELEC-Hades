# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage upscalesrc, switch): an upscaler handed over leaves what the render before left for the next frame
# with something drawn over it, whose key names the upscaler by its address, to be taken (dvbridge_render_set_upscaler())
PAIRS = [('    r->reuse_kind = REUSE_NONE;\n}\n\nbool dvbridge_render_upscaled(', '}\n\nbool dvbridge_render_upscaled(')]
