# what write opened is taken for the confirmed drive without its device number (a file, or another device listed the same)
# fails: 1
PAIRS = [("    if not stat.S_ISBLK(st.st_mode) or _devnum(st.st_rdev) != d.dev:\n        return False\n    again",
          "    if False:\n        return False\n    again")]
