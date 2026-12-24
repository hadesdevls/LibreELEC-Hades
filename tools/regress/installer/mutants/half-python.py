# a Python that others can change is run with the rights of root
# fails: 1
PAIRS = [('        if stat.S_ISREG(st.st_mode) and st.st_uid == 0 and not st.st_mode & 0o022 and os.access(real, os.X_OK):\n',
          '        if stat.S_ISREG(st.st_mode) and os.access(real, os.X_OK):\n')]
