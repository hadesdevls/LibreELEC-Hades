# the partition table of a drive with a space for films is written before that space
# fails: 1
PAIRS = [('''    behind = write_pieces(None, fd, *extra) if extra else None
    os.fsync(fd)
    _pwrite_all(fd, first, 0)
''', '''    _pwrite_all(fd, first, 0)
    behind = write_pieces(None, fd, *extra) if extra else None
''')]
