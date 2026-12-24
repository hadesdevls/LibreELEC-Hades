# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# A mutant of the enhancement layer's module (late_at(), keys_match()): the numbers of a sequence are looked for in the one before it: a random-access picture does not
# start them again.
FILE = 'tools/dvbridge/dvbridge_fel.c'
PAIRS = [
    ('    if (random_access_type(type))\n        f->num_recent_order = 0;\n',
     '    (void)type;\n'),
]
