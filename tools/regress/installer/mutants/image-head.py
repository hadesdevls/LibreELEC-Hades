# the scan does not compare the first MiB it reads with the one read when the image was opened
# fails: 1
PAIRS = [("            if image.sha256 and done < HEAD and piece[:HEAD - done] != image.head[done:HEAD]:\n",
          "            if False:\n")]
