# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage llnits): brighter than mastered without its gate, every scene below the display's peak taken all the
# way up to it (expand_strength() of dvbridge_placebo.c always 1)
PAIRS = [('    return t * t * (3.0f - 2.0f * t);\n',
          '    return 1.0f;\n')]
