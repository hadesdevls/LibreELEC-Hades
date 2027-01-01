# a size inside the name of a drive is marked as a piece of its own
# fails: 1
PAIRS = [("    parts = PIECE_RE.split(text)  # (every other one is a piece)\n", "    parts = [text]\n")]
