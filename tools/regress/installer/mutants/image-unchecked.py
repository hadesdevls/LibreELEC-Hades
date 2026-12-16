# a read of a bound image does not compare what it read with the SHA-256 that was checked
# fails: 2
PAIRS = [("                if self.raw.digest.hexdigest() != self.image.sha256:\n",
          "                if False:\n")]
