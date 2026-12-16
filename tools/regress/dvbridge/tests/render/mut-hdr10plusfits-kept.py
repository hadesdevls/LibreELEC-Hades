# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage hdr10plusfits): what the passes of the render before said kept (time_render() does not start it
# again): a scene that fits, after one that the curve mapped, is not said to fit
PAIRS = [('    r->curve_mapped = false;\n    if (r->passtime || r->curve_given) {\n',
          '    if (r->passtime || r->curve_given) {\n')]
