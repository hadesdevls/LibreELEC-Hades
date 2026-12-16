# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Mutant (stage guifold): A picture drawn again: the copy of it kept also where the packer composites the GUI (132 MB copied for nothing).
PAIRS = [('        if (repeat && !reused && !gui_by_packer(r)) {\n',
          '        if (repeat && !reused) {\n')]
