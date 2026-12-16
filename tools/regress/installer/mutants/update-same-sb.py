# update copies the release that is on a drive that starts with Secure Boot, which its init refuses at every start
# fails: 1
PAIRS = [("        if sb is not False:\n            # Translators", "        if False:\n            # Translators")]
