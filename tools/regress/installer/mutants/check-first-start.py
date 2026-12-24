# a drive that was updated is said not to have started yet
# fails: 1
PAIRS = [("        if dir_find(f.root, 'FIRSTRUN.TXT') is not None and not _u32(s, 0x2C):\n",
          "        if dir_find(f.root, 'FIRSTRUN.TXT') is not None:\n")]
