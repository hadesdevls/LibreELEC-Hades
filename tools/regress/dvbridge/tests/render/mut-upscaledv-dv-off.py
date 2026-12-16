# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage upscaledv): Dolby Vision drawn without the upscaler, as before 2.0 (a plain picture only)
PAIRS = [('                         (plain || (!r->legacy_composer && dvbridge_upscale_for_dolby_vision(up->method)));\n',
          '                         plain;\n')]
