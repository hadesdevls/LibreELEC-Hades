# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Mutant (stage guifold): The GUI composited by the packer of the converted transport: the edges drawn over measured on the picture alone
# (dvbridge_source_cover()), not from the GUI texture: the level 5 block keeps bars that the GUI covers.
PAIRS = [('                        ? dvbridge_source_cover_gui(r->source_packer, rgb, gui_placed(r), margins,\n                                                    &edges)\n',
          '                        ? dvbridge_source_cover(r->source_packer, rgb, margins, &edges)\n')]
