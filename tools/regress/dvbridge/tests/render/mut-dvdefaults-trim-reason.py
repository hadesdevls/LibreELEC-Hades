# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage dvdefaults): the trim pass turned off by the user where it is on by default, said to be off by default
PAIRS = [
    ('                   : on_by_default ? DVBRIDGE_TRIMS_OFF_ASKED\n',
     '                   : on_by_default ? DVBRIDGE_TRIMS_OFF_DEFAULT\n'),
]
