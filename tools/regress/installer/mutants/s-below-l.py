# Ed25519 takes a signature whose S is not below L
# fails: 1
PAIRS = [("    if s >= _L:\n        return False\n", "    if False:\n        return False\n")]
