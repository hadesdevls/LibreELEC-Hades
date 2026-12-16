# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage blacklift) of tools/dvbridge/dvbridge_source.c: the black lifted after the metadata bit is put into the
# chroma, whose scrambling then takes the luma before the lift (ETSI GS CCM 001 V1.1.1 clause 6.4.2): a display would
# read wrong bits wherever the lift changes the parity of a luma. blacklift_check.py must fail it.
PAIRS = [
    ('#define CCM_END \\\n    "    y = ccm_lift(ccm_bright(y));\\n" \\\n',
     '#define CCM_END \\\n    "    y = ccm_bright(y);\\n" \\\n'),
    ('    "    color = ccm_rgb888(y, c);\\n" \\\n',
     '    "    y = ccm_lift(y);\\n" \\\n    "    color = ccm_rgb888(y, c);\\n" \\\n'),
]
