# the sum of the headers of an encrypted storage is not looked at
# fails: 2
PAIRS = [('        if hashlib.sha256(new).digest() != old[448:480]:\n', '        if False:\n')]
