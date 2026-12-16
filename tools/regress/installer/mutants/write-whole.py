# a write to the drive that the kernel cuts short is taken as whole (one pwrite, its count not looked at)
# fails: 1
PAIRS = [("        n = os.pwrite(fd, view, offset)\n        if n <= 0:\n            raise OSError(errno.EIO, f'a write at byte {offset} wrote nothing')\n"
          "        view, offset = view[n:], offset + n\n",
          "        os.pwrite(fd, view, offset)\n        break\n")]
