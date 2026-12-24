# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# The control of lp-mut-4096.py (rg_libplacebo edit file): the same +4096 and -4096, with the texels of the enhancement
# layer kept in 32-bit floats instead of half floats. 32-bit floats hold every value of those texels exactly, so the
# composed planes must be the same bytes as without any change: the difference that lp-mut-4096.py makes comes from the
# half floats alone.
FILE = 'src/renderer.c'
PAIRS = [
    ('color = vec4(t[0], f);', 'color = vec4(t[0], f) + 4096.0;'),
    ('color = vec4(t[3], clamp(f, 0.0, %d.0));', 'color = vec4(t[3], clamp(f, 0.0, %d.0)) + 4096.0;'),
    ('int e = int((p.y & 1) == 0 ? er.x : er.y);', 'int e = int((p.y & 1) == 0 ? er.x : er.y) - 4096;'),
    ('ivec2 e = ivec2((p.x & 1) == 0 ? el.xy : el.zw);', 'ivec2 e = ivec2((p.x & 1) == 0 ? el.xy : el.zw) - 4096;'),
    ('x->fmt4h = x->fmt2h ? ccm_half(gpu, 4) : NULL;',
     'x->fmt4h = pl_find_fmt(gpu, PL_FMT_FLOAT, 4, 32, 32, PL_FMT_CAP_SAMPLEABLE | PL_FMT_CAP_RENDERABLE);'),
]
