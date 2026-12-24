# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage tunnelpack): the rows of the output are taken in the other order as it is packed
PAIRS = [('                    .flipped = at_once ? r->tunnel_flip : formed && r->form_flip, .components = 4,\n',
          '                    .flipped = !at_once && formed && r->form_flip, .components = 4,\n')]
