# the name of a drive is not marked as one piece in the window
# fails: 2
PAIRS = [("    return '\\u200f\\u200e' + re.sub('[\\u200e\\u200f]', '', x) + '\\u200e\\u200f'\n", "    return x\n")]
