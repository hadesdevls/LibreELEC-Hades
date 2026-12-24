# the window can stop a command that writes to a drive
# fails: -
# own: (a window that asks to stop, or that is gone|a whole half: |\.\.\. and is stopped from the window|\.\.\. and what needs the rights of root)
PAIRS = [('        if self.stops:\n            self.stops = False\n',
          '        if True:\n            self.stops = False\n')]
