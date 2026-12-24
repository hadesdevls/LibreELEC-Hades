#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The rules of the disks of a SATA controller in RAID mode (drivers/ata/hades_raid_rules.h); see run-linux.sh.

raid_rules.py header <out>           the header as the patches of the recipe in $RG_TREE make it, as seal_rules.py does
raid_rules.py mutants <header> <dir> one copy of the header for each check marked "raid-check: <name>" in it, without that
                                     check, as seal_rules.py does ("return false;" lets through instead)
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import seal_rules  # noqa: E402

seal_rules.HEADER = 'drivers/ata/hades_raid_rules.h'
seal_rules.MARK = re.compile(r'/\* raid-check: ([a-z0-9-]+) \*/')

if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'header':
        seal_rules.header(sys.argv[2])
    elif len(sys.argv) == 4 and sys.argv[1] == 'mutants':
        seal_rules.mutants(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)
