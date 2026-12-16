# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage dvdefaults): the trim pass for an HDR display off by default, as before 2.0
PAIRS = [
    ('#define DVBRIDGE_TRIM_PASS_HDR_DEFAULT true\n',
     '#define DVBRIDGE_TRIM_PASS_HDR_DEFAULT false\n'),
]
