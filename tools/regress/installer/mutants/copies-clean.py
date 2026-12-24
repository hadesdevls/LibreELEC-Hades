# the storage of a copy gets a new UUID although its file system was not shut down cleanly
# fails: 1
PAIRS = [("    if first[0x3A] & 3 != 1:\n", "    if False:\n")]
