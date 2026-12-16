# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage upscaledv): every upscaler for Dolby Vision, not only those that the fidelity rule took
PAIRS = [('                         (plain || (!r->legacy_composer && dvbridge_upscale_for_dolby_vision(up->method)));\n',
          '                         (plain || !r->legacy_composer);\n')]
