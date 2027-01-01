# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage trims, trimbetween_test) of tools/dvbridge/dvbridge_placebo.c: level 2 taken in metadata of content mapping v4.0.
PAIRS = [
    ('i < m->num_ext_blocks && level == 8 && !content_mapping_4(m); ++i)\n',
     'i < m->num_ext_blocks && level == 8; ++i)\n'),
]
