# a storage that was not put away is copied as if it were whole
# fails: 2
PAIRS = [('        return self.clean and not _u32(self.read(1024, 1024), 0x64) & 0x10000\n',
          '        return True\n')]
