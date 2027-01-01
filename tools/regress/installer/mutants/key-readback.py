# what was written of a code, or of the note that asks for the version before, is not read back
# fails: 2
PAIRS = [('    if not all(read(at, SECTOR) == data for at, data in dict(steps).items()) or not good():\n',
          '    if False:\n')]
