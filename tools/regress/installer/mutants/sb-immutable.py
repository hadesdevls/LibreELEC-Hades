# the immutable flag of an EFI variable that was taken off to write it is not put back
# fails: 2
PAIRS = [("            self._write(self.path(name, guid), struct.pack('<I', attrs) + bytes(data))\n        finally:\n"
          "            self._relock(name, guid, old)\n",
          "            self._write(self.path(name, guid), struct.pack('<I', attrs) + bytes(data))\n        finally:\n"
          "            pass\n")]
