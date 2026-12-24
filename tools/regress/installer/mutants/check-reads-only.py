# a check opens the drive with the right to write
# fails: 1
PAIRS = [('    fd = os.open(path, os.O_RDONLY | os.O_CLOEXEC)\n    try:\n        os.posix_fadvise(fd, 0, 0, os.POSIX_FADV_DONTNEED)\n',
          '    fd = os.open(path, os.O_RDWR | os.O_CLOEXEC)\n    try:\n        os.posix_fadvise(fd, 0, 0, os.POSIX_FADV_DONTNEED)\n')]
