# the room that removing other updates gives back is counted by the size they say (a sparse file, a link, a file with another name)
# fails: 1
PAIRS = [("    return st.st_blocks * 512 if stat.S_ISREG(st.st_mode) and st.st_nlink == 1 else 0\n", "    return os.path.getsize(path)\n")]
