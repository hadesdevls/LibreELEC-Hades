# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage trims): a level 8 block is never taken
PAIRS = [('    } else if (best8 >= 0 && !tie8) {\n',
          '    } else if (0 && best8 >= 0 && !tie8) {\n')]
