# a disk whose sectors are not of 512 bytes (4Kn) is offered to be written
# fails: 1
PAIRS = [("        return T('It is a boot area of a memory chip.')\n    if d.readonly:\n        return T('It is read only.')\n"
          "    if d.sector not in (0, SECTOR):\n",
          "        return T('It is a boot area of a memory chip.')\n    if d.readonly:\n        return T('It is read only.')\n"
          "    if False:\n")]
