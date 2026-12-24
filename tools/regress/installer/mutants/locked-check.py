# the check takes an encrypted storage for one that cannot be read
# fails: 2
PAIRS = [('            closed = luks_uuid(read(0, SECTOR))\n            if closed:\n                self.settings.text', '            closed = None\n            if closed:\n                self.settings.text')]
