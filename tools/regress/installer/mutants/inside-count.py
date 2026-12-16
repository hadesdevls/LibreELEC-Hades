# menus with another number of entries that hide the disks inside the PC than 4 are written to a disk inside the PC
# fails: 1
PAIRS = [('    if len(scan.hides) != HIDE_ENTRIES:\n',
          '    if not scan.hides:\n')]
