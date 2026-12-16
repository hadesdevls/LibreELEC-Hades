# what is seen at a mount point is taken from the first mount there, not the last (something mounted over it passes)
# fails: 1
PAIRS = [("            found = (a[2], _unescape(a[3]), b[0], a[5])\n",
          "            found = found or (a[2], _unescape(a[3]), b[0], a[5])\n")]
