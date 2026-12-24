# Hades is taken off a disk that this system uses
# fails: 1
PAIRS = [("    if d.running or d.system:\n        return sentences(F('This Linux system uses it ({0}).', listed(*(d.system or d.running)[:3])),\n",
          "    if False:\n        return sentences(F('This Linux system uses it ({0}).', listed(*(d.system or d.running)[:3])),\n")]
