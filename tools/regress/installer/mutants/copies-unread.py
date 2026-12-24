# two drives that cannot be read are taken as copies of each other
# fails: 1
PAIRS = [("tuple(a is not None and a == b for a, b in", "tuple(a == b for a, b in")]
