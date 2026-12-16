# a drive that this system refuses to let be written is said to be in use ("something still uses it"), as before
# fails: 1
PAIRS = [("    if error == errno.EBUSY:\n", "    if error in (errno.EBUSY, errno.EACCES, errno.EPERM, errno.EROFS):\n")]
