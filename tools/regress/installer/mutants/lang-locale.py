# the language of a locale is looked for with its encoding and modifier (pt_BR.UTF-8 taken for Portuguese of Portugal)
# fails: 1
PAIRS = [("    v = value.split('.')[0].split('@')[0].replace('-', '_').lower()\n", "    v = value.replace('-', '_').lower()\n")]
