# a policy is taken without the signature of one of its own root keys
# fails: 1
PAIRS = [("    if not policy_signers(data, signature, own_roots):\n", "    if False:\n")]
