# the signature of SHA256SUMS is checked without its label (a signature of a manifest could pass for one of the list)
# fails: 9
PAIRS = [("ed25519_verify(keys[key], SUMS_LABEL + sums,", "ed25519_verify(keys[key], sums,")]
