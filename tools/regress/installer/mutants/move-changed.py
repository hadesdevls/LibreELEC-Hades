# a drive that something writes on while it is read is moved as it came out
# fails: 1
PAIRS = [('    if any(plan.read(at, len(x)) != x for at, x in plan.still):\n', '    if False:\n')]
