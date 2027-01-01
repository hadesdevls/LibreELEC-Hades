
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage darkbars): a scene that is not lit across the frame says how wide its bars are
PAIRS = [('        const unsigned wide = rows ? DVBRIDGE_L5CHECK_WIDE_BANDS : DVBRIDGE_L5CHECK_WIDE_ROW_BANDS;\n',
          '        const unsigned wide = 1;\n')]
