# new identifiers are written to a drive that changed since it was read
# fails: 1
PAIRS = [("        if os.pread(fd, len(old), at) != old:\n", "        if False:\n")]
