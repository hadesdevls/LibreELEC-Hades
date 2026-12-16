# the first MiB of the image is written in its place with the rest (a write cut short leaves a partition table)
# fails: 1
PAIRS = [("                at = keep\n", "                at = 0\n")]
