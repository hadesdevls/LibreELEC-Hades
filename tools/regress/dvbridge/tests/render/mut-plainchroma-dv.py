# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage plainchroma): the chroma of a picture of Dolby Vision with its edges cleaned as well
PAIRS = [('    if (plain && r->chroma_edges)\n', '    if (r->chroma_edges)\n')]
