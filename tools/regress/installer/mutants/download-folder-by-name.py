# a download opens its folder again by its name although that folder was opened already (a folder swapped for a link gets it)
# fails: 1
PAIRS = [("    dfd = dir_fd if dir_fd is not None else os.open(folder, os.O_RDONLY | os.O_DIRECTORY | os.O_CLOEXEC)\n",
          "    dfd = os.open(folder, os.O_RDONLY | os.O_DIRECTORY | os.O_CLOEXEC)\n")]
