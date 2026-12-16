# write does not look at the drive once it is open (without sequence numbers, a drive put in its place is written)
# fails: 1
PAIRS = [("        if not opened_is(fd, d, (path, os.path.abspath(__file__))):\n", "        if False and not opened_is(fd, d, (path, os.path.abspath(__file__))):\n")]
