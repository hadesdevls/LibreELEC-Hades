# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of libplacebo (rg_libplacebo edit file) for the texels of the enhancement layer (ccm_el_texels()), kept in half
# floats: 4096 is added to every code written and taken away by who reads it (libplacebo's luma and chroma here, the
# packing that makes its own luma in mut-rows-4096.py). In exact arithmetic nothing changes; half floats hold no odd
# integer above 4096, so the composed planes must: it shows that the format counts and that the bench sees it.
FILE = 'src/renderer.c'
PAIRS = [
    ('color = vec4(t[0], f);', 'color = vec4(t[0], f) + 4096.0;'),
    ('color = vec4(t[3], clamp(f, 0.0, %d.0));', 'color = vec4(t[3], clamp(f, 0.0, %d.0)) + 4096.0;'),
    ('int e = int((p.y & 1) == 0 ? er.x : er.y);', 'int e = int((p.y & 1) == 0 ? er.x : er.y) - 4096;'),
    ('ivec2 e = ivec2((p.x & 1) == 0 ? el.xy : el.zw);', 'ivec2 e = ivec2((p.x & 1) == 0 ? el.xy : el.zw) - 4096;'),
]
