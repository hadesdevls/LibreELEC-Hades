# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Mutant (stage guifold): COVER_GUI: any alpha of the GUI over a bar draws over it, also where Kodi's composite leaves the picture's alpha
# of 2 (the rounding of its blend): edges taken out that the composite does not.
PAIRS = [('    "    return g != 0.0 && a > uintBitsToFloat(0x33000000u) &&\\n"\n    "           !(a >= uintBitsToFloat(0x33800000u) && a < uintBitsToFloat(0x33C00000u));\\n"\n',
          '    "    return g != 0.0 && a >= 0.0;\\n"\n')]
