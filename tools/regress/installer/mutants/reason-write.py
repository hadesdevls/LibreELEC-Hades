# the reason why writing to a drive failed, in English, put back into what is said
# fails: 1
PAIRS = [("    return Stop(sentences(T('Writing failed. The drive is left without a valid system.'), log_says_why()))\n",
          "    return Stop(sentences(T('Writing failed. The drive is left without a valid system.'), str(e)))\n")]
