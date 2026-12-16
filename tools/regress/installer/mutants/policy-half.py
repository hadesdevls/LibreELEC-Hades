# download takes a policy published in part (its file or its signature alone) for no policy, and uses the keys written
# fails: 1
PAIRS = [("    if pair == [None, None]:\n", "    if None in pair:\n")]
