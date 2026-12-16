# the image is read again by its name, not through the descriptor it was checked through
# fails: 3
PAIRS = [("        return _ImageRead(self)\n",
          "        return gzip.open(self.path, 'rb') if self.gz else open(self.path, 'rb')\n")]
