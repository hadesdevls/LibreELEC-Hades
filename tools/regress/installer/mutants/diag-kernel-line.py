# the kernel line of the diagnostics is not turned on with their switch
# fails: 1
PAIRS = [("            out += [(at, b'1') for at in sorted(self.line | self.buffer)]\n", '            out += []\n')]
