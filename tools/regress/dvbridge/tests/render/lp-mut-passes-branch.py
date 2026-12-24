# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of libplacebo (rg_libplacebo edit file) for passes_test.c: the filter between the columns of the enhancement
# layer with a branch again (src/renderer.c of the patched source). In the shader that packs the picture as it draws
# it, which takes the colour of the neighbour in the quad, the software driver skips a branch that only the invocations
# outside the primitive take: other bytes along the edge of a triangle in every way but the test pattern, which covers
# the picture.
FILE = 'src/renderer.c'
PAIRS = [
    ('          "    ivec2 e = DV_ELV(0), f = DV_ELV(1);                          \\n",\n',
     '          "    if ((p.x & 1) == 0)                                          \\n"\n'
     '          "        return DV_ELV(0);                                        \\n"\n'
     '          "    ivec2 e = DV_ELV(0), f = DV_ELV(1);                          \\n",\n'),
]
