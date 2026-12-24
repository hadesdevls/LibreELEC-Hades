# an encrypted storage that was moved is one that LibreELEC Hades grows without opening it
# fails: 3
PAIRS = [('        self.grows = not self.locked and self.storage_bytes - self.ext4.bytes >= MIB\n', '        self.grows = self.locked or self.storage_bytes - self.ext4.bytes >= MIB\n')]
