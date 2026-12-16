# a link to the file of the list is taken as that file there already (what it leads to can change)
# fails: 1
PAIRS = [("        fd = os.open(name, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK | os.O_CLOEXEC, dir_fd=dir_fd)\n",
          "        fd = os.open(name, os.O_RDONLY | os.O_NONBLOCK | os.O_CLOEXEC, dir_fd=dir_fd)\n")]
