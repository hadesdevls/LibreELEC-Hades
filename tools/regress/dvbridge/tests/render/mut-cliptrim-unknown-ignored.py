# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage cliptrim) of tools/dvbridge/dvbridge_placebo.c: a block whose target is not known passed over, as if it were not there. cliptrim_test must fail it in the check of a block of a target not known beside a known one and no other.
PAIRS = [
    ('        if (!target) {\n            unknown = true;\n            continue;\n        }\n',
     '        if (!target)\n            continue;\n'),
]
