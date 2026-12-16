# a swap on a disk is not looked at
# fails: 1
PAIRS = [("        add(dev, f'swap {path}')\n",
          '        pass\n')]
