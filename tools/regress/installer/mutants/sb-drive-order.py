# the place of the secret of the drive is taken in the map before its entry is in the list of the PC (not the kernel's order)
# fails: 3
PAIRS = [("    entry, data = drives_with(data, n, partuuid, digest, start)\n",
          "    map_take(m, k)\n    os.pwrite(fd, m, at + map_at)\n    steps.append('map')\n"
          "    entry, data = drives_with(data, n, partuuid, digest, start)\n"),
         ("    # (the place taken in the map, last: where the list could not be written, the map is as it was)\n"
          "    map_take(m, k)\n", ""),
         ("        steps.append('map')\n", "")]
