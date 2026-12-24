# a drive whose boot menus are not the known ones gets a new serial number that they do not name
# fails: 2
PAIRS = [("        if len(files) != 2 or [len(x) for x in boots] != [4, 4]", "        if False and [len(x) for x in boots] != [4, 4]"), ("                sum(len(x) for x in disks) != 4:\n", "                False:\n")]
