# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of libplacebo (rg_libplacebo edit file) for passes_test.c: the texel of the enhancement layer read in a branch,
# by the column of the pixel (src/renderer.c of the patched source, ccm_luma_sample()). In the shader that packs the
# picture as it draws it, which takes the colour of the neighbour in the quad, the software driver skips a branch that
# only the invocations outside the primitive take: other bytes along the edge of a triangle in every way but the test
# pattern, which covers the picture. (Until 3.0 the branch was in the filter between the columns of the layer, which
# has now a pass of its own, where nothing reads a neighbour.)
FILE = 'src/renderer.c'
PAIRS = [
    ('            GLSL("vec4 el = texelFetch("$", p >> 1, 0);                      \\n"\n'
     '                 "vec2 er = (p.x & 1) == 0 ? el.xy : el.zw;                  \\n"\n'
     '                 "int e = int((p.y & 1) == 0 ? er.x : er.y);                 \\n", el);\n',
     '            GLSL("vec2 er;                                                   \\n"\n'
     '                 "if ((p.x & 1) == 0)                                        \\n"\n'
     '                 "    er = texelFetch("$", p >> 1, 0).xy;                    \\n"\n'
     '                 "else                                                       \\n"\n'
     '                 "    er = texelFetch("$", p >> 1, 0).zw;                    \\n"\n'
     '                 "int e = int((p.y & 1) == 0 ? er.x : er.y);                 \\n", el, el);\n'),
]
