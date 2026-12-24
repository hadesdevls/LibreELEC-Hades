# the boot sector of a drive keeps the serial number of the image, while its menus name the drive's (it would not start)
# fails: 2
PAIRS = [("        out += [(at, struct.pack('<I', ids.serial)) for at in scan.serial()[1]]\n", "        out += []\n")]
