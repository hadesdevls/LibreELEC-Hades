# a disk on a bus that the kernel does not name ("other") said with the kernel's word, in English
# fails: 1
PAIRS = [('        if self.transport in TRANSPORT_NAMES:\n            bits.append(TRANSPORT_NAMES[self.transport])\n',
          '        if self.transport:\n            bits.append(TRANSPORT_NAMES.get(self.transport, self.transport.upper()))\n')]
