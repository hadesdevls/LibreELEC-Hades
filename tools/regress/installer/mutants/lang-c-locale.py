# the list LANGUAGE is read with the locale C as well, which gettext does not do
# fails: 1
PAIRS = [("    wanted = [] if locale in ('', 'C', 'POSIX') or locale.startswith('C.') else os.environ.get('LANGUAGE', '').split(':')\n",
          "    wanted = os.environ.get('LANGUAGE', '').split(':')\n")]
