# a name of the drive goes as it is into the folder of the copy
# fails: 1
PAIRS = [('                safe = safe_name(n, taken)\n',
          '                safe = n\n'),
         ('    clean = \'\'.join(\'_\' if ord(c) < 32 or c in \'<>:"/\\\\|?*\\x7f\' else c for c in name)\n',
          '    clean = name\n')]
