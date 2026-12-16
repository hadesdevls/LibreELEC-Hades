# a disk inside the PC is written with the entries that hide the disks inside the PC as they are (they would hide that disk itself)
# fails: 2
PAIRS = [('    return id_patches(scan, ids, esp=True) + [(at, put) for at in sorted(scan.hides)]\n',
          '    return id_patches(scan, ids, esp=True)\n')]
