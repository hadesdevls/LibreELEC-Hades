# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage upscaledv): a picture that the composer did not compose is shown as the upscaler drew it
PAIRS = [('    const bool uncomposed = r->upscale_tried && !plain && !reused && rendered && !ccm_composed;\n',
          '    const bool uncomposed = false;\n')]
