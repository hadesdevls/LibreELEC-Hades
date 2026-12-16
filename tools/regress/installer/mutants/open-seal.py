# the seal of LibreELEC Hades is said to refuse the drive on a system that is not sealed
# fails: 1
PAIRS = [("        if sealed and error == errno.EACCES:\n", "        if error == errno.EACCES:\n")]
