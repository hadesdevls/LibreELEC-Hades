# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage trims): a level 8 block for the display goes before a level 2 one
PAIRS = [('        if (best >= 0 && !tie)\n            continue; /* listed only: a level 2 block is for the display */\n',
          ''),
         ('    if (best >= 0 && !tie) {\n        const AVDOVIDmData *e = av_dovi_get_ext(m, best);\n',
          '    if (best >= 0 && !tie && best8 < 0) {\n        const AVDOVIDmData *e = av_dovi_get_ext(m, best);\n')]
