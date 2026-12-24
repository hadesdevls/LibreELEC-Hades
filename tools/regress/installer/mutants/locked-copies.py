# taken off a drive, the copy of the header of its encrypted storage, with its keys, stays on the boot partition
# fails: 1
PAIRS = [("                self.copies = header_copies(files) if self.locked else []\n", '')]
