# the storage is taken as mounted where a folder of it is bound, not only where it is mounted whole
# fails: 1
PAIRS = [("    return e is not None and e[0] == dev and e[1] == '/' and e[2] == fstype\n",
          "    return e is not None and e[0] == dev and e[2] == fstype\n")]
