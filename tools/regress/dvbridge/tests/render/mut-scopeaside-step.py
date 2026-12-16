# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage scopeaside): the picture aside drawn at its own step-down level, not at the main renderer's
PAIRS = [('    aside->step = main->step;\n    aside->legacy_composer = main->legacy_composer;\n',
          '    aside->legacy_composer = main->legacy_composer;\n')]
