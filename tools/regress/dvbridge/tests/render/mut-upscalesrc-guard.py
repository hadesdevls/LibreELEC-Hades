# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage upscalesrc): the values of a luma that the upscaler's shaders drew are held below the top code only,
# not above 0, and one that is not a number is not taken as 0 (dvbridge_source_scale_from())
PAIRS = [('    "            v = vec2(c > 0.0 ? min(c, code_top) : 0.0, 0.0) / code_scale;\\n"\n',
          '    "            v = vec2(min(c, code_top), 0.0) / code_scale;\\n"\n')]
