# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage cliptrim) of tools/dvbridge/dvbridge_placebo.c: taken with the trims of the mapping off. cliptrim_test must fail it in the checks with the trims off and no other.
PAIRS = [
    ('    if (!m || !m->trims || !metadata || (uintptr_t)metadata % _Alignof(AVDOVIMetadata) ||\n',
     '    if (!m || !metadata || (uintptr_t)metadata % _Alignof(AVDOVIMetadata) ||\n'),
]
