# the first MiB of the image is written in its place with the rest (a write cut short leaves a partition table)
# fails: 3
PAIRS = [("\n                    at = keep\n", "\n                    at = 0\n")]
