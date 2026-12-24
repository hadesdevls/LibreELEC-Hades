# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage preview): a composed frame with nothing over it sent as one with something over its bars
PAIRS = [('    if (cover != DVBRIDGE_COVER_NONE) {\n        unsigned margins[4], edges = 0, known = 0;\n',
          '    {\n        unsigned margins[4], edges = 0, known = 0;\n'),
         ('        subtitles_gone(r);\n    } else if (r->sub_gone) {\n', '        subtitles_gone(r);\n    }\n    if (r->sub_gone) {\n')]
