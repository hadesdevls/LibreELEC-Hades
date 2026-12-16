# a drive listed again is taken for the one that was confirmed without the PARTUUIDs of its partitions
# fails: 1
PAIRS = [("                [(p.number, p.start, p.size, p.dev, p.uuid) for p in x.partitions])\n",
          "                [(p.number, p.start, p.size, p.dev) for p in x.partitions])\n")]
