# with neither a window nor a terminal, the program ends as if all went well
# fails: 1
PAIRS = [('    say(usage())\n    return 2\n',
          '    say(usage())\n    return 0\n')]
