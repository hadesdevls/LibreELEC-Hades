# update --secure-boot writes the secret into the storage it opened without checking that it is on the confirmed drive
# fails: 3
PAIRS = [("                if not same_device(fd, d):\n                    raise Stop(",
          "                if False:\n                    raise Stop(")]
