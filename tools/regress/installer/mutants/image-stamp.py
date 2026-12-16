# the write does not look at the size and time of the image file before it erases the drive
# fails: 1
PAIRS = [("    if image.sha256 and image.changed():\n",
          "    if False:\n")]
