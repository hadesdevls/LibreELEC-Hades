# the window can stop a command that writes to a drive
# fails: -
# own: (a window that asks to stop, or that is gone|a whole half: |\.\.\. and is stopped from the window|\.\.\. and what needs the rights of root|an error that was not foreseen: )
PAIRS = [('        elif self.stops:\n            self.stops = False\n',
          '        else:\n            self.stops = False\n')]
