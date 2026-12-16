# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage scopeaside): the mapping given never set on the renderer aside (it draws the picture as composed)
PAIRS = [('        if (!dvbridge_render_hdr10_mapping(aside, mapped ? mapping : NULL))\n            return false;\n',
          '        (void)0;\n')]
