# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage preview): the small picture drawn aside at the lowest step-down level leaves the main renderer there
PAIRS = [('    aside->step = main->step;\n    aside->legacy_composer = main->legacy_composer;\n',
          '    aside->step = 2;\n    ((struct dvbridge_renderer *)(size_t)main)->step = 2;\n'
          '    aside->legacy_composer = main->legacy_composer;\n')]
