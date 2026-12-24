# write asks one thing more, which today's scripts would not answer
# fails: 5
PAIRS = [("        raise Stop(T('Cancelled. Nothing was written.'))\n    unmount_all(d)\n",
          "        raise Stop(T('Cancelled. Nothing was written.'))\n    ask('Ready? ')\n    unmount_all(d)\n")]
