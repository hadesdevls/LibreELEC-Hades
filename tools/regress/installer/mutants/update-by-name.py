# the update file is copied from its name, not from the descriptor it was checked through
# fails: 2
PAIRS = [("    _copy_checked(tar if v.fd is None else v.fd, dest, v.size, v.hash)\n",
          "    _copy_checked(tar, dest, v.size, v.hash)\n")]
