# the end of the drive past the image is not read back: a last MiB that was not erased passes
# fails: 1
PAIRS = [("    elif tail is not None and tail >= image.size:\n", "    elif False:\n")]
