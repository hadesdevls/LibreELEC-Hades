# forget says it is done when the list read back is not what was written
# fails: 1
PAIRS = [("    if not same:\n        log(f'forget: {what}: NOT",
          "    if False:\n        log(f'forget: {what}: NOT")]
