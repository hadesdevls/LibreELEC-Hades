# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage cliptrim) of tools/dvbridge/dvbridge_placebo.c: the last of two blocks for the target taken. cliptrim_test must fail it in the check of two blocks for the target and no other.
PAIRS = [
    ('            if (!own) {\n                own = e;\n                own_l10 = target_l10;\n            }\n',
     '            own = e;\n            own_l10 = target_l10;\n'),
]
