# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_source.c for passes_test.c (rg_edit): the two roundings of the luma that the
# packing makes itself, one unit short: that of the composed codes and that of the rows of a scaled picture (read one by
# one, and from the columns of four rows a texel). native and scaled must give other bytes than the reference, which
# draws its luma.
PAIRS = [
    ('#define OWN_ROUND "clamp(floor((v + 8.0) ', '#define OWN_ROUND "clamp(floor((v + 7.0) '),
    ('        acc += w[i] * int(texelFetch(luma_plane, ivec2(q.x, clamp(first + i, 0, last_row)), 0).r);\\n"\n'
     '    "    return float(clamp((acc + (1 << 15)) >> 16, 0, code_max));\\n"\n    "}\\n");',
     '        acc += w[i] * int(texelFetch(luma_plane, ivec2(q.x, clamp(first + i, 0, last_row)), 0).r);\\n"\n'
     '    "    return float(clamp((acc + (1 << 14)) >> 16, 0, code_max));\\n"\n    "}\\n");'),
    ('lo(a.w) * t.x + hi(a.w) * t.y + lo(b.x) * t.z + hi(b.x) * t.w + lo(b.y) * u;\\n"\n'
     '    "    return float(clamp((acc + (1 << 15)) >> 16, 0, code_max));\\n"\n',
     'lo(a.w) * t.x + hi(a.w) * t.y + lo(b.x) * t.z + hi(b.x) * t.w + lo(b.y) * u;\\n"\n'
     '    "    return float(clamp((acc + (1 << 14)) >> 16, 0, code_max));\\n"\n'),
]
