# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage greyramp): the lift of the display's black with the power of 4 for every black: of one above a quarter
# of the display's range the ramp goes down just above black
PAIRS = [('dvbridge_black > 0.25 ? dvbridge_black * pow(f, vec3(1.0 / dvbridge_black))',
          'dvbridge_black > 1.25 ? dvbridge_black * pow(f, vec3(1.0 / dvbridge_black))')]
