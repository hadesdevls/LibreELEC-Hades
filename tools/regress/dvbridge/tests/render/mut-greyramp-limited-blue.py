# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage greyramp): the limited range of the copy into 10 bits with blue's black a code higher than red's and
# green's
PAIRS = [('        c = (c * 876.0 + 64.0) / 1023.0;\\n',
          '        c = (c * 876.0 + vec3(64.0, 64.0, 65.0)) / 1023.0;\\n')]
