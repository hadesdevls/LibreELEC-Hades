# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# For every libplacebo that the bench builds (rg_libplacebo): the memory of a table for a shader is no number at all before the
# table is made, so that an entry that is read and was not written shows at once. As malloc() leaves it, it is seen only
# with some luck: one run in thousands had the peak of a picture black (libplacebo-9991)
FILE = 'src/shaders/lut.c'
PAIRS = [('            pl_cache_obj_resize(NULL, &obj, buf_size);\n',
          '            pl_cache_obj_resize(NULL, &obj, buf_size);\n            memset(obj.data, 0xFF, buf_size);\n')]
