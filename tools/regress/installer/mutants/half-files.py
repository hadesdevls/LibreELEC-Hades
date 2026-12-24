# the half with the rights of root opens the files of the person as root
# fails: 1
PAIRS = [('    return as_person() if FRONT else contextlib.nullcontext()\n',
          '    return contextlib.nullcontext()\n')]
