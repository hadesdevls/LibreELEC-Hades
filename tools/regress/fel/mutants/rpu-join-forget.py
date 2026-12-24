# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# A mutant of the enhancement layer's module: what is known of the packets before a join is forgotten there.
FILE = 'tools/dvbridge/dvbridge_fel.c'
PAIRS = [
    ('    f->zero_twice = false;\n    f->zero = zero;\n}\n',
     '    f->zero_twice = false;\n    f->zero = zero;\n    forget_base_times(f, true);\n    forget_ring(f);\n    own_forget(f);\n    f->last_base = AV_NOPTS_VALUE;\n}\n'),
]
