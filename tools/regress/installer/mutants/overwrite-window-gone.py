# a window that is gone ends the overwriting that was confirmed
# fails: 1
PAIRS = [('        if not self.soft:\n            self.stop()  # (nobody',
          '        if True:\n            self.stop()  # (nobody')]
