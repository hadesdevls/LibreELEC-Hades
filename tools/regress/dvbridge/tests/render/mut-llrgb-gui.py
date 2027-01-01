# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage llrgb): the GUI of a frame of plain RGB left to the packer
PAIRS = [('        r->ll_gui = ok && r->low_latency && !r->ll_rgb && !r->source && r->drawn_gui &&\n',
          '        r->ll_gui = ok && r->low_latency && !r->source && r->drawn_gui &&\n'),
         ('        return !r->ll_rgb && dvbridge_gl_pack_gui_curve(', '        return dvbridge_gl_pack_gui_curve(')]
