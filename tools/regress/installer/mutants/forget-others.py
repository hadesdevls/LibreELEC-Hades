# forget takes out the last entry of the list of the PC, not the one of the drive
# fails: 4
PAIRS = [('    out += data[DRIVES_HEAD:DRIVES_HEAD + i * DRIVES_ENTRY]\n    out += data[DRIVES_HEAD + (i + 1) * DRIVES_ENTRY:DRIVES_HEAD + n * DRIVES_ENTRY]\n',
          '    out += data[DRIVES_HEAD:DRIVES_HEAD + (n - 1) * DRIVES_ENTRY]\n')]
