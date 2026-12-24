# the copy can be read by the other people of this PC
# fails: 1
PAIRS = [("os.O_NOFOLLOW | os.O_CLOEXEC, 0o600, dir_fd=parent)\n            try:\n                with os.fdopen(fd, 'w+b')",
          "os.O_NOFOLLOW | os.O_CLOEXEC, 0o644, dir_fd=parent)\n            try:\n                with os.fdopen(fd, 'w+b')")]
