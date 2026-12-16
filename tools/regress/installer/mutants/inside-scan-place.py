# the parameter that hides the disks inside the PC is taken outside the system partition too
# fails: 2
PAIRS = [('                    if buf_at + i >= start and buf_at + i + len(HIDE_INTERNAL) <= end:\n',
          '                    if True:\n')]
