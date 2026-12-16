# an image older than hades.otherdisks=hide gets it all the same on a disk inside the PC
# fails: 1
PAIRS = [("    put = (HIDE_OTHERS if scan.others else b'').ljust(len(HIDE_INTERNAL))\n",
          '    put = HIDE_OTHERS.ljust(len(HIDE_INTERNAL))\n')]
