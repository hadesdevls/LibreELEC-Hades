# a part of a download that is a link, or a file with another name, is taken as a part to continue (root writes where it leads)
# fails: 1
PAIRS = [("            if st is not None and (not stat.S_ISREG(st.st_mode) or st.st_nlink != 1):\n                raise Stop(refused)\n",
          "            if False:\n                raise Stop(refused)\n")]
