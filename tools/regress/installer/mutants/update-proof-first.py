# the update is copied before its proof: a copy cut short leaves the proof of another file next to its name
# fails: 1
PAIRS = [("    # (the proof first, then the file:", "    _copy_checked(tar if v.fd is None else v.fd, dest, v.size, v.hash)\n    # (the proof first, then the file:"),
         ("            _write_small(os.path.join(folder, n), data)\n    _copy_checked(tar if v.fd is None else v.fd, dest, v.size, v.hash)\n",
          "            _write_small(os.path.join(folder, n), data)\n")]
