# the file of a disk or the folder of EFI variables of the tests may be under /dev, /proc or /sys
# fails: 1
PAIRS = [("    if (any(real == top or real.startswith(top + '/') for top in ('/dev', '/proc', '/sys')) or\n"
          "            fstype in TEST_REFUSED_FS", "    if (fstype in TEST_REFUSED_FS")]
