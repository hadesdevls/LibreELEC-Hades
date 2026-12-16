# download writes the signed files next to the download by their path again, not in the folder that it opened
# fails: 1
PAIRS = [("                    _write_small(n, data, dfd)\n",
          "                    _write_small(os.path.join(folder, n), data)\n")]
