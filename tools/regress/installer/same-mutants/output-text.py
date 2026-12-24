# a word of what a write says is another one
# fails: 2
PAIRS = [("        raise Stop(T('Cancelled. Nothing was written.'))\n    unmount_all(d)\n",
          "        raise Stop(T('Cancelled. Nothing was written.') + ' ')\n    unmount_all(d)\n")]
