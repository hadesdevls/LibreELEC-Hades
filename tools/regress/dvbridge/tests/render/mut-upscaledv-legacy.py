# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage upscaledv): the upscaler also where libplacebo's reshaping composes the picture
PAIRS = [('                         (plain || (!r->legacy_composer && dvbridge_upscale_for_dolby_vision(up->method)));\n',
          '                         (plain || dvbridge_upscale_for_dolby_vision(up->method));\n')]
