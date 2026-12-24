# a disk with something built on it (device mapper, md, bcache) may be written
# fails: 1
PAIRS = [("    if d.holders:\n        return F('{0} is built on it: this program does not erase it.', listed(*d.holders))\n    if re.",
          "    if False:\n        return F('{0} is built on it: this program does not erase it.', listed(*d.holders))\n    if re.")]
