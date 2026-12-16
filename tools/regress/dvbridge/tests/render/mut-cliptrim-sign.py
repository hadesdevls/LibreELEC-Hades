# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage cliptrim) of tools/dvbridge/dvbridge_placebo.c: codes below 2048 taken too (and 0, which FFmpeg leaves where a block carries none). cliptrim_test must fail it in the checks of codes below 2048 and of no clip trim and no other.
PAIRS = [
    ('        if (code < DVBRIDGE_TRIM_NEUTRAL || code > 4095)\n',
     '        if (code > 4095)\n'),
]
