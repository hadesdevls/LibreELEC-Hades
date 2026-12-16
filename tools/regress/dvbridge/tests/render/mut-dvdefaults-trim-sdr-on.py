# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage dvdefaults): the trim pass for SDR on by default
PAIRS = [
    ('#define DVBRIDGE_TRIM_PASS_SDR_DEFAULT false\n',
     '#define DVBRIDGE_TRIM_PASS_SDR_DEFAULT true\n'),
]
