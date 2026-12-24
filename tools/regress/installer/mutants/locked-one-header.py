# moved, only one of the two headers of an encrypted storage gets the new identifier
# fails: 4
PAIRS = [('        out.append((i * size, old[:LUKS_FIRST], bytes(new[:LUKS_FIRST])))\n', '        out = out or [(i * size, old[:LUKS_FIRST], bytes(new[:LUKS_FIRST]))]\n')]
