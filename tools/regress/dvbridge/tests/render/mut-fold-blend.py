# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Mutant (stage guifold): The check of the GPU's blend (cover_gui_blends()) supposes that every alpha of the GUI draws over the picture: it
# fails on a GPU that rounds as the bounds say, and the packer never composites the GUI where the level 5 block is
# measured.
PAIRS = [('    return g != 0.0f && a > 0x1p-25f && !(a >= 0x1p-24f && a < 0x1.8p-24f);\n',
          '    return g != 0.0f && a >= 0.0f;\n')]
