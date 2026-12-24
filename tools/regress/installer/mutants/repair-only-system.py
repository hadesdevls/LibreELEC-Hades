# a repair writes a change that is outside the system partition
# fails: 1
PAIRS = [('    return [(at, data) for at, data in out if start <= at < start + ids.system[1]]\n',
          '    return out\n')]
