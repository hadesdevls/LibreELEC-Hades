# a repair writes the first MiB in its place, and not last
# fails: 2
PAIRS = [('                keep = min(len(piece), max(0, HEAD - done))\n',
          '                keep = 0\n')]
