# a signed file is written through a link left at the name of its part (root would write where it leads)
# fails: 1
PAIRS = [("    if _part_at(dir_fd, part) is not None:\n        os.remove(part, dir_fd=dir_fd)\n"
          "    fd = os.open(part, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW | os.O_CLOEXEC, 0o644, dir_fd=dir_fd)\n",
          "    fd = os.open(part, os.O_WRONLY | os.O_CREAT | os.O_TRUNC | os.O_CLOEXEC, 0o644, dir_fd=dir_fd)\n")]
