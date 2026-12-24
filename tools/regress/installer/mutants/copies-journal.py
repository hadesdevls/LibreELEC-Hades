# the storage of a copy gets a new UUID with a journal that puts the old superblock back
# fails: 2
PAIRS = [("    if _u32(first, 0x60) & 4:\n", "    if False:\n")]
