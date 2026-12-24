# the window can stop a command that writes to a drive
# fails: 1
PAIRS = [('        if self.stops:\n            self.stops = False\n',
          '        if True:\n            self.stops = False\n')]
