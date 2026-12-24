# the same password typed on another keyboard does not open the copy
# fails: 1
PAIRS = [("unicodedata.normalize('NFC', password).encode(), os.urandom(16)",
          'password.encode(), os.urandom(16)')]
