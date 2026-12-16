# the reason why an image cannot start with Secure Boot, in English, put back into what is said
# fails: 1
PAIRS = [("    return sentences(T('This image cannot start with Secure Boot.'), log_says_why() if reason else '')\n",
          "    return sentences(T('This image cannot start with Secure Boot.'), reason)\n")]
