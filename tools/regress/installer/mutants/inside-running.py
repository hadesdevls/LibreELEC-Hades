# the disk that this Linux system starts from (its root, /boot or the EFI system partition) may be written
# fails: 1
PAIRS = [("    if d.running:\n        return F('This Linux system starts from it",
          "    if False:\n        return F('This Linux system starts from it")]
