# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Mutant (stage guifold): pack_gles300.frag, the form with quad operations: the GUI mixed by its alpha, not by its square as Kodi's composite.
PAIRS = [('        float a = g.a * g.a;\n        if (quad_all(a == 1.0)) {\n',
          '        float a = g.a;\n        if (quad_all(a == 1.0)) {\n')]
