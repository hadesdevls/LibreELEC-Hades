# a disk with other partitions is taken as one that has Hades alone
# fails: 3
PAIRS = [('        self.whole = all(p[3] in (system[2], storage[2]) or p[0] == RESERVED_TYPE for p in gpt)\n',
          '        self.whole = True\n')]
