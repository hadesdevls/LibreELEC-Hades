# the partition table of the other disk is not taken away before it is written
# fails: 10
PAIRS = [('''    zeros = bytes(HEAD)
    last = (plan.size - HEAD) // SECTOR * SECTOR
    _pwrite_all(fd, zeros, 0)
''', '''    zeros = bytes(HEAD)
    last = (plan.size - HEAD) // SECTOR * SECTOR
''')]
