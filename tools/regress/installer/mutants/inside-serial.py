# a disk inside the PC whose serial number cannot be read may be written (it cannot be confirmed by it)
# fails: 2
PAIRS = [("        if not d.known or len(re.sub(r'\\W', '', d.serial)) < 4:\n",
          '        if False:\n')]
