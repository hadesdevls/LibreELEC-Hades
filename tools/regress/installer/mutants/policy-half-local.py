# a policy or a signature alone next to a file is taken for no policy, without a word
# fails: 1
PAIRS = [("            if any(os.path.lexists(os.path.join(folder, n)) for n in (POLICY_NAME, POLICY_NAME + '.sig')):\n",
          "            if False:\n")]
