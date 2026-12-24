# a disk that does not keep what is written gets its partition table all the same
# fails: 1
PAIRS = [('    if read_pieces(fd, plan.pieces, progress, cancelled) != sent:\n', '    if False:\n')]
